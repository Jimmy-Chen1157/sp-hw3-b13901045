#ifndef THREADTOOL
#define THREADTOOL
#include <signal.h>
#include <setjmp.h>
#include <stdio.h>
#include <stdlib.h>
#include "queue.h"

#define WORKER_MAX 16
#define TASK_MAX 16

enum worker_event { WORKER_YIELD = 1001, WORKER_RETURN, WORKER_JOIN,
                    WORKER_SIGALRM, WORKER_SIGTSTP };

struct tcb {
    int id;
    int type;
    int arg;
    int i, x, y, z, num[11];
    int priority;  // 0 代表高優先權 (High)，1 代表低優先權 (Low)
    int waiting_for;
    int return_value;
    int has_env; // 0 代表沒有 checkpoint，1 代表有 checkpoint
    int completed;
    jmp_buf env;
};

struct worker {
    int worker_id;
    int has_job; // 0 代表空閒，1 代表忙碌
    struct tcb *current_task; // 指向當前正在執行的 tcb
    jmp_buf tmp_env; /* retained for compatibility with the supplied main.c */
};

extern void assign_jmp_buf(jmp_buf *dest, jmp_buf *src);

extern int timeslice;
extern int num_worker;
extern int num_task;
extern jmp_buf sched_buf;
extern Queue ready_queue_high;
extern Queue ready_queue_low;
extern Queue waiting_queue;
extern struct tcb *CURRENT_TASK;
extern int CURRENT_WORKER_ID;
extern struct worker *workers[WORKER_MAX];
extern int task_completed[TASK_MAX];
extern int task_return_values[TASK_MAX];
extern sigset_t base_mask, tstp_mask, alrm_mask;

void sighandler(int signo);
void scheduler();
void worker_main(int worker_id);

#define tcb_create(_type, _id, _arg, _init_priority) { \
    struct tcb *new_task = malloc(sizeof(struct tcb)); \
    if (new_task == NULL) { perror("malloc"); exit(EXIT_FAILURE); } \
    new_task->id = (_id); new_task->type = (_type); new_task->arg = (_arg); \
    new_task->i = new_task->x = new_task->y = new_task->z = 0; \
    for (int _j = 0; _j < 11; ++_j) new_task->num[_j] = 0; \
    new_task->priority = (_init_priority); new_task->waiting_for = -1; \
    new_task->return_value = 0; new_task->has_env = 0; new_task->completed = 0; \
    enqueue(new_task->priority == 0 ? &ready_queue_high : &ready_queue_low, new_task); \
}

#define worker_create(_worker_id) { \
    workers[_worker_id]->worker_id = (_worker_id); \
    workers[_worker_id]->has_job = 0; \
    workers[_worker_id]->current_task = NULL; \
}

#define worker_init(_worker_id)   \
    volatile int tmp, prime, a, b, value, d;  \
    do { \
        if (setjmp(workers[_worker_id]->tmp_env) == 0) { \
          for (int id = 0; id < num_worker; ++id) \
            assign_jmp_buf(&workers[id]->tmp_env, &workers[_worker_id]->tmp_env); \
        } \
    } while (0); \

#define worker_return(_val) { \
    CURRENT_TASK->return_value = (_val); \
    CURRENT_TASK->completed = 1;         \
    longjmp(sched_buf, WORKER_RETURN);   \
}

#define worker_yield() { \
    if (setjmp(CURRENT_TASK->env) == 0) { \
      CURRENT_TASK->has_env = 1;          \
      sigset_t pending;     \
      sigemptyset(&pending); \
      sigpending(&pending); \
      if (sigismember(&pending, SIGTSTP)) {\
        sigprocmask(SIG_UNBLOCK, &tstp_mask, NULL); }\
      else if (sigismember(&pending, SIGALRM)) {\
        sigprocmask(SIG_UNBLOCK, &alrm_mask, NULL); }\
      else { longjmp(sched_buf, WORKER_YIELD); }\
    } \
}

#define worker_join(_task_id) { \
    CURRENT_TASK->waiting_for = (_task_id);      \
    if (setjmp(CURRENT_TASK->env) == 0) {        \
      CURRENT_TASK->has_env = 1;                 \
      longjmp(sched_buf, WORKER_JOIN); } \
}

#endif // THREADTOOL
