#include "threadtools.h"
#include <stdio.h>
#include <unistd.h>

/* Execute one resumable Task step on the assigned Worker pthread. */
void worker_main(int worker_id) {

    worker_init(worker_id);

    for (;;) {
    if (CURRENT_TASK->type == 1) {
        CURRENT_TASK->i++;
        if (CURRENT_TASK->i <= 2) CURRENT_TASK->x = CURRENT_TASK->y = 1;
        else {
            tmp = CURRENT_TASK->y;
            CURRENT_TASK->y = CURRENT_TASK->x + CURRENT_TASK->y;
            CURRENT_TASK->x = tmp;
        }
        printf("[Worker %d]Task %d (Fibonacci): f(%d) = %d\n",
               CURRENT_WORKER_ID, CURRENT_TASK->id, CURRENT_TASK->i, CURRENT_TASK->y);
        sleep(1);
        if (CURRENT_TASK->i == CURRENT_TASK->arg) worker_return(CURRENT_TASK->y);
        worker_yield();
    } else if (CURRENT_TASK->type == 2) {
        CURRENT_TASK->i++;
        if (CURRENT_TASK->i == 1) CURRENT_TASK->y = 1;
        else CURRENT_TASK->y *= CURRENT_TASK->i;
        printf("[Worker %d]Task %d (Factorial): %d! = %d\n",
               CURRENT_WORKER_ID, CURRENT_TASK->id, CURRENT_TASK->i, CURRENT_TASK->y);
        sleep(1);
        if (CURRENT_TASK->i == CURRENT_TASK->arg) worker_return(CURRENT_TASK->y);
        worker_yield();
    } else if (CURRENT_TASK->type == 3) {
        CURRENT_TASK->i++;
        if (CURRENT_TASK->i == 1) {
            CURRENT_TASK->y = 2;
        } else if (CURRENT_TASK->i == 2) {
            CURRENT_TASK->y = 3;
        } else {
            do {
                prime = 1;
                CURRENT_TASK->y += 2;
                for (d = 2; d * d <= CURRENT_TASK->y; d += 1)
                  if (CURRENT_TASK->y % d == 0) prime = 0; 
            } while (!prime);
        }
        printf("[Worker %d]Task %d (Prime): Found #%d -> %d\n",
               CURRENT_WORKER_ID, CURRENT_TASK->id, CURRENT_TASK->i, CURRENT_TASK->y);
        sleep(1);
        if (CURRENT_TASK->i == CURRENT_TASK->arg) worker_return(CURRENT_TASK->y);
        worker_yield();
    } else if (CURRENT_TASK->type == 4) {
        if (CURRENT_TASK->i == 0) {
            CURRENT_TASK->num[0] = (unsigned int)CURRENT_TASK->arg >> 16;
            CURRENT_TASK->num[1] = CURRENT_TASK->arg & 0xFFFF;
            printf("[Worker %d]Task %d (Adder): Waiting for target#%d value...\n",
                   CURRENT_WORKER_ID, CURRENT_TASK->id, CURRENT_TASK->num[0]);
            CURRENT_TASK->i = 1;
            worker_join(CURRENT_TASK->num[0]);
        }
        if (CURRENT_TASK->i == 1) {
            printf("[Worker %d]Task %d (Adder): Waiting for target#%d value...\n",
                   CURRENT_WORKER_ID, CURRENT_TASK->id, CURRENT_TASK->num[1]);
            CURRENT_TASK->i = 2;
            worker_join(CURRENT_TASK->num[1]);
        }
        a = CURRENT_TASK->num[0];
        b = CURRENT_TASK->num[1];
        value = task_return_values[a] + task_return_values[b];
        printf("[Worker %d]Task %d (Adder): target#%d + target#%d = %d\n",
               CURRENT_WORKER_ID, CURRENT_TASK->id, a, b, value);
        sleep(1);
        worker_return(value);
    } else {
        fprintf(stderr, "Error: Unknown task type %d.\n", CURRENT_TASK->type);
        worker_return(-1);
    }
    }
}
