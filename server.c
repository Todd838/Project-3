#include "server.h"

int chat_serv_sock_fd = -1;   /* server socket */

/////////////////////////////////////////////
// USE THESE LOCKS AND COUNTER TO SYNCHRONIZE

int numReaders = 0;                                   // number of active readers
pthread_mutex_t mutex = PTHREAD_MUTEX_INITIALIZER;    // protects numReaders
pthread_mutex_t rw_lock = PTHREAD_MUTEX_INITIALIZER;  // held by a writer, or by the readers as a group

/////////////////////////////////////////////

char const *server_MOTD = "Thanks for connecting to the BisonChat Server.\n\nchat>";

/* Set by the SIGINT handler. Only this flag is touched inside the handler. */
volatile sig_atomic_t shutting_down = 0;

static int active_clients = 0;
static pthread_mutex_t active_lock = PTHREAD_MUTEX_INITIALIZER;

/* ---------- reader-writer lock ----------
 * Many readers may hold the lock together. A writer holds it alone.
 * The first reader locks rw_lock, and the last reader unlocks it. */

void read_lock(void) {
   pthread_mutex_lock(&mutex);
   numReaders++;
   if (numReaders == 1)
      pthread_mutex_lock(&rw_lock);
   pthread_mutex_unlock(&mutex);
}

void read_unlock(void) {
   pthread_mutex_lock(&mutex);
   numReaders--;
   if (numReaders == 0)
      pthread_mutex_unlock(&rw_lock);
   pthread_mutex_unlock(&mutex);
}

void write_lock(void) {
   pthread_mutex_lock(&rw_lock);
}

void write_unlock(void) {
   pthread_mutex_unlock(&rw_lock);
}

/* ---------- client counting ---------- */

void client_started(void) {
   pthread_mutex_lock(&active_lock);
   active_clients++;
   pthread_mutex_unlock(&active_lock);
}

void client_finished(void) {
   pthread_mutex_lock(&active_lock);
   active_clients--;
   pthread_mutex_unlock(&active_lock);
}

int clients_active(void) {
   int n;
   pthread_mutex_lock(&active_lock);
   n = active_clients;
   pthread_mutex_unlock(&active_lock);
   return n;
}

/* ---------- signals ---------- */

/* Ctrl-C only sets a flag. main() does the real shutdown work. */
void sigintHandler(int sig_num) {
   (void)sig_num;
   shutting_down = 1;
}

/* ---------- main ---------- */

int main(int argc, char **argv) {
   struct sigaction sa;
   struct user *u;
   char const *bye = "\nServer is shutting down. Goodbye!\n";

   (void)argc;
   (void)argv;

   /* Install SIGINT without SA_RESTART so a blocked accept() returns EINTR. */
   memset(&sa, 0, sizeof sa);
   sa.sa_handler = sigintHandler;
   sigemptyset(&sa.sa_mask);
   sa.sa_flags = 0;
   sigaction(SIGINT, &sa, NULL);

   /* Writing to a socket whose client has gone away must not kill the server. */
   signal(SIGPIPE, SIG_IGN);

   // create the default room for all clients to join when initially connecting
   write_lock();
   add_room(DEFAULT_ROOM);
   write_unlock();

   // Open server socket
   chat_serv_sock_fd = get_server_socket();

   // get ready to accept connections
   if (start_server(chat_serv_sock_fd, BACKLOG) == -1) {
      printf("start server error\n");
      exit(1);
   }
   printf("Server Launched! Listening on PORT: %d\n", PORT);

   // Main execution loop
   while (!shutting_down) {
      int new_client = accept_client(chat_serv_sock_fd);
      if (new_client == -1) {
         if (shutting_down) break;   // Ctrl-C interrupted accept()
         continue;
      }

      // Each thread gets its own heap copy of the socket number.
      // Passing &new_client would hand threads a stack slot that the loop overwrites.
      int *arg = malloc(sizeof *arg);
      pthread_t tid;
      if (arg == NULL) { close(new_client); continue; }
      *arg = new_client;

      client_started();
      if (pthread_create(&tid, NULL, client_receive, arg) != 0) {
         perror("pthread_create");
         free(arg);
         close(new_client);
         client_finished();
         continue;
      }
      pthread_detach(tid);      // nobody joins these threads, so detach them
   }

   /* ---------- graceful shutdown ---------- */
   printf("\n--------CLOSING ACTIVE USERS--------\n");

   close(chat_serv_sock_fd);    // no new connections from here on

   // Tell everyone, then shut down their sockets.
   // shutdown() makes each client thread's recv() return 0, so the thread cleans up itself.
   write_lock();
   for (u = user_head; u != NULL; u = u->next) {
      send(u->socket, bye, strlen(bye), 0);
      shutdown(u->socket, SHUT_RDWR);
   }
   write_unlock();

   // Wait until every client thread has removed its user and exited.
   while (clients_active() > 0)
      usleep(20000);

   // Only now is it safe to free the data structures.
   write_lock();
   free_all();
   write_unlock();

   pthread_mutex_destroy(&rw_lock);
   pthread_mutex_destroy(&mutex);
   pthread_mutex_destroy(&active_lock);

   printf("Server closed. Memory freed.\n");
   return 0;
}

int get_server_socket(void) {
   int opt = TRUE;
   int master_socket;
   struct sockaddr_in address;

   // create a master socket
   if ((master_socket = socket(AF_INET, SOCK_STREAM, 0)) == 0) {
      perror("socket failed");
      exit(EXIT_FAILURE);
   }

   // allow the port to be reused right away after a restart
   if (setsockopt(master_socket, SOL_SOCKET, SO_REUSEADDR, (char *)&opt, sizeof(opt)) < 0) {
      perror("setsockopt");
      exit(EXIT_FAILURE);
   }

   address.sin_family = AF_INET;
   address.sin_addr.s_addr = INADDR_ANY;
   address.sin_port = htons(PORT);

   if (bind(master_socket, (struct sockaddr *)&address, sizeof(address)) < 0) {
      perror("bind failed");
      exit(EXIT_FAILURE);
   }

   return master_socket;
}

int start_server(int serv_socket, int backlog) {
   int status = 0;
   if ((status = listen(serv_socket, backlog)) == -1) {
      printf("socket listen error\n");
   }
   return status;
}

int accept_client(int serv_sock) {
   int reply_sock_fd = -1;
   socklen_t sin_size = sizeof(struct sockaddr_storage);
   struct sockaddr_storage client_addr;

   // accept a connection request; the returned fd talks to this one client
   if ((reply_sock_fd = accept(serv_sock, (struct sockaddr *)&client_addr, &sin_size)) == -1) {
      if (!shutting_down)
         printf("socket accept error\n");
   }
   return reply_sock_fd;
}
