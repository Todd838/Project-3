#ifndef LIST_H
#define LIST_H

#define NAME_LEN 30

struct user;

/* A generic link that points at a user.
 * Used for room membership lists and for direct-connection (DM) lists. */
struct link {
   struct user *user;
   struct link *next;
};

struct room {
   char name[NAME_LEN];
   struct link *members;     /* users currently in this room */
   struct room *next;
};

struct user {
   char username[NAME_LEN];
   int socket;
   struct link *dms;         /* users this user is directly connected to */
   struct user *next;
};

extern struct user *user_head;
extern struct room *room_head;

/* Users. The caller must hold the appropriate lock (see server.c). */
struct user *find_user(const char *name);
struct user *add_user(int socket, const char *name);
void remove_user(struct user *u);   /* removes u from every room and DM list, then frees it */

/* Rooms */
struct room *find_room(const char *name);
struct room *add_room(const char *name);
int room_has_member(struct room *r, struct user *u);
int room_add_member(struct room *r, struct user *u);     /* 1 = added, 0 = already a member */
int room_remove_member(struct room *r, struct user *u);  /* 1 = removed, 0 = was not a member */
int shares_room(struct user *a, struct user *b);

/* Direct connections (DMs). Always stored on both users. */
int dm_connected(struct user *a, struct user *b);
void dm_connect(struct user *a, struct user *b);
void dm_disconnect(struct user *a, struct user *b);

/* Frees every user, room and link. Used during shutdown. */
void free_all(void);

#endif
