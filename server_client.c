#include "server.h"

#define HELP_TEXT \
   "login <username>  - log in with a username\n" \
   "create <room>     - create a room\n" \
   "join <room>       - join a room\n" \
   "leave <room>      - leave a room\n" \
   "users             - list all users\n" \
   "rooms             - list all rooms\n" \
   "connect <user>    - direct message (DM) a user\n" \
   "disconnect <user> - end a direct connection\n" \
   "exit or logout    - leave the chat\n" \
   "Anything else is sent as a chat message."

/* Sends text followed by the chat> prompt. */
static void send_text(int sock, const char *text) {
   char out[MAXBUFF];
   snprintf(out, sizeof out, "%s\nchat>", text);
   send(sock, out, strlen(out), 0);
}

/* Appends src to dst without overflowing cap. */
static void append(char *dst, size_t cap, const char *src) {
   size_t len = strlen(dst);
   if (len + 1 < cap)
      snprintf(dst + len, cap - len, "%s", src);
}

/* Each command below follows the same pattern:
 *   1. take the lock
 *   2. change or read the data structures
 *   3. release the lock
 *   4. send the reply
 * Sending after unlocking keeps a slow client from blocking everyone else. */

static void cmd_login(struct user *me, const char *arg) {
   char reply[256];

   if (arg == NULL) { send_text(me->socket, "usage: login <username>"); return; }
   if (strlen(arg) >= NAME_LEN) { send_text(me->socket, "name too long (max 29 characters)"); return; }

   write_lock();
   if (strcmp(me->username, arg) == 0)
      snprintf(reply, sizeof reply, "you are already logged in as %s", arg);
   else if (find_user(arg) != NULL)
      snprintf(reply, sizeof reply, "the name %s is taken", arg);
   else {
      /* Rooms and DMs point at the user struct, not its name, so they update automatically. */
      strncpy(me->username, arg, NAME_LEN - 1);
      snprintf(reply, sizeof reply, "logged in as %s", arg);
   }
   write_unlock();

   send_text(me->socket, reply);
}

static void cmd_create(struct user *me, const char *arg) {
   char reply[256];

   if (arg == NULL) { send_text(me->socket, "usage: create <room>"); return; }
   if (strlen(arg) >= NAME_LEN) { send_text(me->socket, "room name too long (max 29 characters)"); return; }

   write_lock();
   if (find_room(arg) != NULL)
      snprintf(reply, sizeof reply, "room %s already exists", arg);
   else {
      add_room(arg);
      snprintf(reply, sizeof reply, "created room %s", arg);
   }
   write_unlock();

   send_text(me->socket, reply);
}

static void cmd_join(struct user *me, const char *arg) {
   char reply[256];
   struct room *r;

   if (arg == NULL) { send_text(me->socket, "usage: join <room>"); return; }

   write_lock();
   r = find_room(arg);
   if (r == NULL)
      snprintf(reply, sizeof reply, "no room named %s", arg);
   else if (room_add_member(r, me))
      snprintf(reply, sizeof reply, "joined %s", arg);
   else
      snprintf(reply, sizeof reply, "you are already in %s", arg);
   write_unlock();

   send_text(me->socket, reply);
}

static void cmd_leave(struct user *me, const char *arg) {
   char reply[256];
   struct room *r;

   if (arg == NULL) { send_text(me->socket, "usage: leave <room>"); return; }

   write_lock();
   r = find_room(arg);
   if (r == NULL)
      snprintf(reply, sizeof reply, "no room named %s", arg);
   else if (room_remove_member(r, me))
      snprintf(reply, sizeof reply, "left %s", arg);
   else
      snprintf(reply, sizeof reply, "you are not in %s", arg);
   write_unlock();

   send_text(me->socket, reply);
}

static void cmd_users(struct user *me) {
   char out[MAXBUFF] = "Users online:";
   struct user *u;

   read_lock();
   for (u = user_head; u != NULL; u = u->next) {
      append(out, sizeof out, "\n  ");
      append(out, sizeof out, u->username);
      if (u == me)
         append(out, sizeof out, " (you)");
   }
   read_unlock();

   send_text(me->socket, out);
}

static void cmd_rooms(struct user *me) {
   char out[MAXBUFF] = "Rooms:";
   struct room *r;

   read_lock();
   for (r = room_head; r != NULL; r = r->next) {
      append(out, sizeof out, "\n  ");
      append(out, sizeof out, r->name);
      if (room_has_member(r, me))
         append(out, sizeof out, " (joined)");
   }
   read_unlock();

   send_text(me->socket, out);
}

static void cmd_connect(struct user *me, const char *arg) {
   char reply[256], note[256];
   int peer_sock = -1;
   struct user *target;

   if (arg == NULL) { send_text(me->socket, "usage: connect <user>"); return; }

   write_lock();
   target = find_user(arg);
   if (target == NULL)
      snprintf(reply, sizeof reply, "no user named %s", arg);
   else if (target == me)
      snprintf(reply, sizeof reply, "you cannot connect to yourself");
   else if (dm_connected(me, target))
      snprintf(reply, sizeof reply, "you are already connected to %s", arg);
   else {
      dm_connect(me, target);
      peer_sock = target->socket;
      snprintf(reply, sizeof reply, "connected to %s", arg);
      snprintf(note, sizeof note, "%s connected to you", me->username);
   }
   write_unlock();

   send_text(me->socket, reply);
   if (peer_sock != -1)
      send_text(peer_sock, note);
}

static void cmd_disconnect(struct user *me, const char *arg) {
   char reply[256], note[256];
   int peer_sock = -1;
   struct user *target;

   if (arg == NULL) { send_text(me->socket, "usage: disconnect <user>"); return; }

   write_lock();
   target = find_user(arg);
   if (target == NULL)
      snprintf(reply, sizeof reply, "no user named %s", arg);
   else if (!dm_connected(me, target))
      snprintf(reply, sizeof reply, "you are not connected to %s", arg);
   else {
      dm_disconnect(me, target);
      peer_sock = target->socket;
      snprintf(reply, sizeof reply, "disconnected from %s", arg);
      snprintf(note, sizeof note, "%s disconnected from you", me->username);
   }
   write_unlock();

   send_text(me->socket, reply);
   if (peer_sock != -1)
      send_text(peer_sock, note);
}

/* Sends a chat line to everyone who shares a room with the sender or is a DM peer. */
static void send_chat(struct user *me, const char *text) {
   char msg[MAXBUFF];
   struct user *u;
   int count = 0;

   snprintf(msg, sizeof msg, "\n::%s> %s\nchat>", me->username, text);

   read_lock();
   for (u = user_head; u != NULL; u = u->next) {
      if (u == me)
         continue;
      if (shares_room(me, u) || dm_connected(me, u)) {
         send(u->socket, msg, strlen(msg), 0);
         count++;
      }
   }
   read_unlock();

   if (count == 0)
      send_text(me->socket, "(no one received that: join a room or connect to a user)");
   else
      send_text(me->socket, "");
}

/* Handles one line from the client. Returns 1 if the client asked to exit. */
static int handle_command(struct user *me, const char *line) {
   char work[MAXBUFF];
   char *save = NULL;
   char *cmd, *arg;

   strncpy(work, line, sizeof work - 1);
   work[sizeof work - 1] = '\0';

   cmd = strtok_r(work, " \t", &save);
   if (cmd == NULL) {              /* blank line: just show the prompt again */
      send_text(me->socket, "");
      return 0;
   }
   arg = strtok_r(NULL, " \t", &save);

   if (strcmp(cmd, "login") == 0)            cmd_login(me, arg);
   else if (strcmp(cmd, "create") == 0)      cmd_create(me, arg);
   else if (strcmp(cmd, "join") == 0)        cmd_join(me, arg);
   else if (strcmp(cmd, "leave") == 0)       cmd_leave(me, arg);
   else if (strcmp(cmd, "users") == 0)       cmd_users(me);
   else if (strcmp(cmd, "rooms") == 0)       cmd_rooms(me);
   else if (strcmp(cmd, "connect") == 0)     cmd_connect(me, arg);
   else if (strcmp(cmd, "disconnect") == 0)  cmd_disconnect(me, arg);
   else if (strcmp(cmd, "help") == 0)        send_text(me->socket, HELP_TEXT);
   else if (strcmp(cmd, "exit") == 0 || strcmp(cmd, "logout") == 0) {
      send_text(me->socket, "Goodbye!");
      return 1;
   }
   else
      send_chat(me, line);         /* not a command, so it is a chat message */

   return 0;
}

/* One thread per client. */
void *client_receive(void *ptr) {
   int client = *(int *)ptr;      /* socket */
   char buffer[MAXBUFF];
   char guest[NAME_LEN];
   struct user *me = NULL;
   int done = 0;

   free(ptr);

   send(client, server_MOTD, strlen(server_MOTD), 0);

   // Every new connection is a GUEST and starts in the Lobby.
   snprintf(guest, sizeof guest, "guest%d", client);

   write_lock();
   if (find_user(guest) == NULL) {
      me = add_user(client, guest);
      if (me != NULL)
         room_add_member(find_room(DEFAULT_ROOM), me);
   }
   write_unlock();

   if (me == NULL) {
      /* Only possible if someone logged in as "guestN" with this socket number. */
      send_text(client, "server is full or name conflict, try reconnecting");
      close(client);
      client_finished();
      return NULL;
   }

   while (!done) {
      int n = recv(client, buffer, sizeof buffer - 1, 0);
      char *save = NULL;
      char *line;

      if (n <= 0)                 /* 0 = client closed, -1 = error, or shutdown() */
         break;

      buffer[n] = '\0';
      // telnet may send several lines in one packet
      for (line = strtok_r(buffer, "\r\n", &save); line != NULL && !done;
           line = strtok_r(NULL, "\r\n", &save))
         done = handle_command(me, line);
   }

   // Clean up. The user struct is freed here, so me must not be used after this.
   write_lock();
   remove_user(me);
   write_unlock();

   close(client);
   client_finished();
   return NULL;
}
