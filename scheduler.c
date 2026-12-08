#include "threadtools.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <setjmp.h>
#include <time.h>
#include <unistd.h>


void assign_jmp_buf(jmp_buf *dest, jmp_buf *src) {
    if (dest == src) return;
    if (dest == NULL) {
        fprintf(stderr, "Error: NULL pointer passed to assign_jmp_buf\n");
        exit(EXIT_FAILURE);
    }
    if (src == NULL) memset(dest, 0, sizeof(jmp_buf));
    else memcpy(dest, src, sizeof(jmp_buf));
}

static struct tcb *take_ready(void) {
    struct tcb *t = dequeue(&ready_queue_high);
    if (t == NULL) t = dequeue(&ready_queue_low);
    return t;
}

static void put_ready(struct tcb *t) {
    enqueue(t->priority == 0 ? &ready_queue_high : &ready_queue_low, t);
}

static void put_wait(struct tcb *t) {
    enqueue(&waiting_queue, t);
}

void sighandler(int signo) {
    if (signo == SIGALRM) {
        printf("Caught SIGALRM\n");
        alarm(timeslice);
    } else if (signo == SIGTSTP) {
        printf("Caught SIGTSTP\n");
    }
    sigprocmask(SIG_SETMASK, &base_mask, NULL);
    longjmp(sched_buf, signo == SIGALRM ? WORKER_SIGALRM : WORKER_SIGTSTP);
}


static void assign_idle_workers(void) {
    for (int i = 0; i < num_worker; ++i) {
        if (!workers[i]->has_job && workers[i]->current_task == NULL) {
            struct tcb *task = take_ready();
            if (task == NULL) return;
            workers[i]->current_task = task;
            workers[i]->has_job = 1;
        }
    }
}

static int next_worker(int from) {
    for (int offset = 1; offset <= num_worker; ++offset) {
        int i = (from + offset) % num_worker;
        if (workers[i]->has_job && workers[i]->current_task != NULL) return i;
    }
    return -1;
}

static void wake_waiters(int completed_id) {
    QueueNode *previous = NULL;
    QueueNode *node = waiting_queue.head;
    while (node != NULL) {
        QueueNode *next = node->next;
        struct tcb *waiter = node->tcb;
        if (waiter->waiting_for == completed_id) {
            waiter->waiting_for = -1;
            if (previous == NULL) waiting_queue.head = next;
            else previous->next = next;
            if (waiting_queue.tail == node) waiting_queue.tail = previous;
            waiting_queue.size--;
            free(node);
            put_ready(waiter);
        } else {
            previous = node;
        }
        node = next;
    }
}

void scheduler(void) {
    assign_idle_workers();
    CURRENT_WORKER_ID = next_worker(-1);
    if (CURRENT_WORKER_ID < 0) goto finished;
    CURRENT_TASK = workers[CURRENT_WORKER_ID]->current_task;
    struct worker * volatile trapped_worker; 
    struct tcb * volatile trapped_task; volatile int event;
    event = setjmp(sched_buf);
    trapped_worker = workers[CURRENT_WORKER_ID];
    trapped_task = trapped_worker->current_task;
    switch (event) {
    case 0:
        if (CURRENT_TASK == NULL) break;
        worker_main(CURRENT_WORKER_ID);

    case WORKER_SIGALRM:
        CURRENT_WORKER_ID = next_worker(CURRENT_WORKER_ID);
        if (CURRENT_WORKER_ID < 0) break;
        CURRENT_TASK = workers[CURRENT_WORKER_ID]->current_task;
        if (CURRENT_TASK->has_env) longjmp(CURRENT_TASK->env, 1);
        longjmp(workers[CURRENT_WORKER_ID]->tmp_env, 1);

    case WORKER_SIGTSTP:
        trapped_task->priority = 1 - CURRENT_TASK->priority;
        put_ready(trapped_task);
        trapped_worker->current_task = take_ready();
        trapped_worker->has_job = trapped_worker->current_task != NULL;
        CURRENT_WORKER_ID = next_worker(CURRENT_WORKER_ID);
        if (CURRENT_WORKER_ID < 0) break;
        CURRENT_TASK = workers[CURRENT_WORKER_ID]->current_task;
        if (CURRENT_TASK->has_env) longjmp(CURRENT_TASK->env, 1);
        longjmp(workers[CURRENT_WORKER_ID]->tmp_env, 1);

    case WORKER_RETURN:
        wake_waiters(trapped_task->id);
        task_completed[trapped_task->id] = 1;
        task_return_values[trapped_task->id] = trapped_task->return_value;
        trapped_worker->has_job = 0;
        trapped_worker->current_task = NULL;
        assign_idle_workers();
        CURRENT_WORKER_ID = next_worker(CURRENT_WORKER_ID);
        if (CURRENT_WORKER_ID < 0) break;
        CURRENT_TASK = workers[CURRENT_WORKER_ID]->current_task;
        if (CURRENT_TASK->has_env) longjmp(CURRENT_TASK->env, 1);
        longjmp(workers[CURRENT_WORKER_ID]->tmp_env, 1);
         
    case WORKER_JOIN:
        if (task_completed[trapped_task->waiting_for]) longjmp(trapped_task->env, 1);
        put_wait(trapped_task);
        trapped_worker->current_task = take_ready();
        trapped_worker->has_job = trapped_worker->current_task != NULL;
        CURRENT_WORKER_ID = next_worker(CURRENT_WORKER_ID);
        if (CURRENT_WORKER_ID < 0) break;
        CURRENT_TASK = workers[CURRENT_WORKER_ID]->current_task;
        if (CURRENT_TASK->has_env) longjmp(CURRENT_TASK->env, 1);
        longjmp(workers[CURRENT_WORKER_ID]->tmp_env, 1);
    
    case WORKER_YIELD:
        longjmp(trapped_task->env, 1);
    default:
        break;
    }
finished:
    printf("All tasks have completed. Exiting program.\n");
}
