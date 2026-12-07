#ifndef SERVER_H
#define SERVER_H

/* System Header Files */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <errno.h>
#include <sys/types.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <signal.h>
#include <sys/wait.h>
#include <netdb.h>
#include <ctype.h>
#include <pthread.h>

/* Local Header Files */
#include "list.h"

#define TRUE   1
#define FALSE  0
#define PORT 8888
#define MAXBUFF 2096
#define BACKLOG 10
#define DEFAULT_ROOM "Lobby"

/* Globals defined in server.c */
extern int chat_serv_sock_fd;
extern int numReaders;
extern pthread_mutex_t mutex;
extern pthread_mutex_t rw_lock;
extern char const *server_MOTD;
extern volatile sig_atomic_t shutting_down;

/* Reader-writer lock helpers (defined in server.c) */
void read_lock(void);
void read_unlock(void);
void write_lock(void);
void write_unlock(void);

/* Client counting, used so shutdown can wait for threads to finish */
void client_started(void);
void client_finished(void);
int clients_active(void);

/* prototypes */
int get_server_socket(void);
int start_server(int serv_socket, int backlog);
int accept_client(int serv_sock);
void sigintHandler(int sig_num);
void *client_receive(void *ptr);

#endif
