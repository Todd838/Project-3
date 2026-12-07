#include <stdlib.h>
#include <string.h>
#include "list.h"

struct user *user_head = NULL;
struct room *room_head = NULL;

/* ---------- generic link helpers ---------- */

static int link_has(struct link *l, struct user *u) {
   for (; l != NULL; l = l->next)
      if (l->user == u) return 1;
   return 0;
}

static void link_add(struct link **list, struct user *u) {
   struct link *l;
   if (link_has(*list, u)) return;         /* no duplicates */
   l = malloc(sizeof *l);
   l->user = u;
   l->next = *list;                        /* insert at front */
   *list = l;
}

static void link_remove(struct link **list, struct user *u) {
   struct link **p = list;
   while (*p != NULL) {
      if ((*p)->user == u) {
         struct link *dead = *p;
         *p = dead->next;
         free(dead);
         return;
      }
      p = &(*p)->next;
   }
}

static void link_free(struct link *l) {
   while (l != NULL) {
      struct link *next = l->next;
      free(l);
      l = next;
   }
}

/* ---------- users ---------- */

struct user *find_user(const char *name) {
   struct user *u;
   for (u = user_head; u != NULL; u = u->next)
      if (strcmp(u->username, name) == 0) return u;
   return NULL;
}

struct user *add_user(int socket, const char *name) {
   struct user *u = calloc(1, sizeof *u);
   if (u == NULL) return NULL;
   u->socket = socket;
   strncpy(u->username, name, NAME_LEN - 1);
   u->dms = NULL;
   u->next = user_head;                    /* insert at front */
   user_head = u;
   return u;
}

void remove_user(struct user *u) {
   struct room *r;
   struct user *o;
   struct user **p;

   /* 1. take u out of every room */
   for (r = room_head; r != NULL; r = r->next)
      link_remove(&r->members, u);

   /* 2. take u out of every other user's DM list */
   for (o = user_head; o != NULL; o = o->next)
      link_remove(&o->dms, u);

   /* 3. free u's own DM list */
   link_free(u->dms);
   u->dms = NULL;

   /* 4. unlink u from the user list and free it */
   p = &user_head;
   while (*p != NULL && *p != u)
      p = &(*p)->next;
   if (*p != NULL)
      *p = u->next;
   free(u);
}

/* ---------- rooms ---------- */

struct room *find_room(const char *name) {
   struct room *r;
   for (r = room_head; r != NULL; r = r->next)
      if (strcmp(r->name, name) == 0) return r;
   return NULL;
}

struct room *add_room(const char *name) {
   struct room *r = calloc(1, sizeof *r);
   if (r == NULL) return NULL;
   strncpy(r->name, name, NAME_LEN - 1);
   r->members = NULL;
   r->next = room_head;
   room_head = r;
   return r;
}

int room_has_member(struct room *r, struct user *u) {
   return link_has(r->members, u);
}

int room_add_member(struct room *r, struct user *u) {
   if (link_has(r->members, u)) return 0;
   link_add(&r->members, u);
   return 1;
}

int room_remove_member(struct room *r, struct user *u) {
   if (!link_has(r->members, u)) return 0;
   link_remove(&r->members, u);
   return 1;
}

/* True if a and b are both in at least one common room. */
int shares_room(struct user *a, struct user *b) {
   struct room *r;
   for (r = room_head; r != NULL; r = r->next)
      if (link_has(r->members, a) && link_has(r->members, b))
         return 1;
   return 0;
}

/* ---------- direct connections ---------- */

int dm_connected(struct user *a, struct user *b) {
   return link_has(a->dms, b);
}

void dm_connect(struct user *a, struct user *b) {
   link_add(&a->dms, b);
   link_add(&b->dms, a);
}

void dm_disconnect(struct user *a, struct user *b) {
   link_remove(&a->dms, b);
   link_remove(&b->dms, a);
}

/* ---------- cleanup ---------- */

void free_all(void) {
   struct user *u, *nu;
   struct room *r, *nr;

   for (u = user_head; u != NULL; u = nu) {
      nu = u->next;
      link_free(u->dms);
      free(u);
   }
   user_head = NULL;

   for (r = room_head; r != NULL; r = nr) {
      nr = r->next;
      link_free(r->members);   /* frees links only; the users were freed above */
      free(r);
   }
   room_head = NULL;
}
