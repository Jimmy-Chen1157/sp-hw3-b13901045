#include "threadtools.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

pthread_mutex_t scheduler_mutex = PTHREAD_MUTEX_INITIALIZER;
pthread_cond_t scheduler_condition = PTHREAD_COND_INITIALIZER;
int scheduler_stopping = 0;

void assign_jmp_buf(jmp_buf *dest, jmp_buf *src) {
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

void sighandler(int signo) {
    if (signo == SIGALRM) {
        printf("Caught SIGALRM\n");
        alarm(timeslice);
    } else if (signo == SIGTSTP) {
        printf("Caught SIGTSTP\n");
    }
}

/* Called only at a Task yield point. Signals stay blocked in every thread. */
int worker_signal_event() {
    sigset_t pending, chosen;
    struct timespec zero = {0, 0};
    int signo;

    sigpending(&pending);
    if (sigismember(&pending, SIGTSTP)) signo = SIGTSTP;
    else if (sigismember(&pending, SIGALRM)) signo = SIGALRM;
    else return 0;

    sigemptyset(&chosen);
    sigaddset(&chosen, signo);
    if (sigtimedwait(&chosen, NULL, &zero) != signo) return 0;
    sighandler(signo);
    return signo == SIGTSTP ? WORKER_SIGTSTP : WORKER_SIGALRM;
}

void *worker_thread_entry(void *arg) {
    struct worker *worker = arg;

    for (;;) {
        pthread_mutex_lock(&scheduler_mutex);
        while (!worker->run && !scheduler_stopping)
            pthread_cond_wait(&worker->condition, &scheduler_mutex);
        if (scheduler_stopping) {
            pthread_mutex_unlock(&scheduler_mutex);
            return NULL;
        }
        worker->run = 0;
        pthread_mutex_unlock(&scheduler_mutex);

        worker_main(worker->worker_id);

        pthread_mutex_lock(&scheduler_mutex);
        worker->reported = 1;
        pthread_cond_signal(&scheduler_condition);
        pthread_mutex_unlock(&scheduler_mutex);
    }
}

static void wake_worker(struct worker *worker) {
    if (worker->current_task == NULL) return;
    worker->has_job = 1;
    worker->reported = 0;
    worker->run = 1;
    pthread_cond_signal(&worker->condition);
}

static void assign_idle_workers(void) {
    for (int i = 0; i < num_worker; ++i) {
        if (workers[i]->current_task == NULL) {
            struct tcb *task = take_ready();
            if (task != NULL) {
                workers[i]->current_task = task;
                workers[i]->has_job = 1;
            }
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
    int completed_count = 0;
    int current;

    pthread_mutex_lock(&scheduler_mutex);
    assign_idle_workers();
    current = workers[0]->has_job ? 0 : next_worker(num_worker - 1);
    if (current >= 0) wake_worker(workers[current]);
    pthread_mutex_unlock(&scheduler_mutex);

    while (completed_count < num_task) {
        pthread_mutex_lock(&scheduler_mutex);
        int worker_id = -1;
        while (worker_id < 0) {
            for (int i = 0; i < num_worker; ++i) {
                if (workers[i]->reported) {
                    worker_id = i;
                    break;
                }
            }
            if (worker_id < 0) pthread_cond_wait(&scheduler_condition, &scheduler_mutex);
        }

        struct worker *worker = workers[worker_id];
        struct tcb *task = worker->current_task;
        int event = worker->event;
        worker->reported = 0;

        if (event == WORKER_RETURN) {
            task->completed = 1;
            task_completed[task->id] = 1;
            task_return_values[task->id] = task->return_value;
            worker->current_task = NULL;
            worker->has_job = 0;
            completed_count++;
            wake_waiters(task->id);
            assign_idle_workers();
            current = next_worker(worker_id);
        } else if (event == WORKER_JOIN) {
            int target = worker->join_target;
            if (task_completed[target]) {
                current = worker_id;
            } else {
                task->waiting_for = target;
                enqueue(&waiting_queue, task);
                worker->current_task = NULL;
                worker->has_job = 0;
                assign_idle_workers();
                current = next_worker(worker_id);
            }
        } else if (event == WORKER_SIGTSTP) {
            task->priority = 1 - task->priority;
            put_ready(task);
            worker->current_task = NULL;
            worker->has_job = 0;
            assign_idle_workers();
            current = next_worker(worker_id);
        } else if (event == WORKER_SIGALRM) {
            current = next_worker(worker_id);
        } else {
            /* A regular yield ends one step; this Worker keeps its Task. */
            current = worker_id;
        }

        if (completed_count < num_task && current < 0)
            current = next_worker(worker_id);
        if (completed_count < num_task && current >= 0)
            wake_worker(workers[current]);

        pthread_mutex_unlock(&scheduler_mutex);
    }

    printf("All tasks have completed. Exiting program.\n");
    pthread_mutex_lock(&scheduler_mutex);
    scheduler_stopping = 1;
    for (int i = 0; i < num_worker; ++i)
        pthread_cond_signal(&workers[i]->condition);
    pthread_mutex_unlock(&scheduler_mutex);

    for (int i = 0; i < num_worker; ++i) {
        pthread_join(workers[i]->thread, NULL);
        pthread_cond_destroy(&workers[i]->condition);
    }
}
