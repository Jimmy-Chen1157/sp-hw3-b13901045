#include "threadtools.h"
#include <stdio.h>
#include <unistd.h>

/* Execute one resumable Task step on the assigned Worker pthread. */
void worker_main(int worker_id) {
    struct worker *worker = workers[worker_id];
    worker_init(worker_id);
    struct tcb *task = worker->current_task;

    if (task->type == 1) {
        task->i++;
        if (task->i <= 2) task->x = task->y = 1;
        else {
            int tmp = task->y;
            task->y = task->x + task->y;
            task->x = tmp;
        }
        printf("[Worker %d]Task %d (Fibonacci): f(%d) = %d\n",
               worker_id, task->id, task->i, task->y);
        sleep(1);
        if (task->i == task->arg) worker_return(task->y);
        worker_yield();
    } else if (task->type == 2) {
        task->i++;
        if (task->i == 1) task->y = 1;
        else task->y *= task->i;
        printf("[Worker %d]Task %d (Factorial): %d! = %d\n",
               worker_id, task->id, task->i, task->y);
        sleep(1);
        if (task->i == task->arg) worker_return(task->y);
        worker_yield();
    } else if (task->type == 3) {
        int candidate;
        int prime;
        do {
            candidate = ++task->x;
            prime = candidate >= 2;
            for (int d = 2; d * d <= candidate && prime; ++d)
                if (candidate % d == 0) prime = 0;
        } while (!prime);
        task->i++;
        task->y = candidate;
        printf("[Worker %d]Task %d (Prime): Found #%d -> %d\n",
               worker_id, task->id, task->i, task->y);
        sleep(1);
        if (task->i == task->arg) worker_return(task->y);
        worker_yield();
    } else if (task->type == 4) {
        if (task->i == 0) {
            task->num[0] = (unsigned int)task->arg >> 16;
            task->num[1] = task->arg & 0xFFFF;
            printf("[Worker %d]Task %d (Adder): Waiting for target#%d value...\n",
                   worker_id, task->id, task->num[0]);
            task->i = 1;
            worker_join(task->num[0]);
        }
        if (task->i == 1) {
            printf("[Worker %d]Task %d (Adder): Waiting for target#%d value...\n",
                   worker_id, task->id, task->num[1]);
            task->i = 2;
            worker_join(task->num[1]);
        }
        int a = task->num[0];
        int b = task->num[1];
        int value = task_return_values[a] + task_return_values[b];
        printf("[Worker %d]Task %d (Adder): target#%d + target#%d = %d\n",
               worker_id, task->id, a, b, value);
        sleep(1);
        worker_return(value);
    } else {
        fprintf(stderr, "Error: Unknown task type %d.\n", task->type);
        worker_return(-1);
    }
}
