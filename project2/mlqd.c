/*
    COMP3520 - Multi-level queue dispatcher, considering starvation

    usage:

        ./mlqd <TESTFILE>
        where <TESTFILE> is the name of a job list
*/

/* Include files */
#include "mlqd.h"

int main(int argc, char* argv[]){

    /*** Main variables declaration ***/

    FILE * input_list_stream = NULL;
    PcbPtr dispatch_queue = NULL;
    PcbPtr l0_queue = NULL;
    PcbPtr l1_queue = NULL;
    PcbPtr l2_queue = NULL;
    PcbPtr current_process = NULL;
    PcbPtr process = NULL;
    int timer = 0;
    int t0 = 0;
    int t1 = 0;
    int t2 = 0;
    int W = 0;

    int turnaround_time, response_time;
    double av_turnaround_time = 0.0;
    double av_wait_time = 0.0;
    double av_response_time = 0.0;
    int n = 0;

//  1. Populate the dispatch queue
    if (argc <= 0)
    {
        fprintf(stderr, "FATAL: Bad arguments array\n");
        exit(EXIT_FAILURE);
    }
    else if (argc != 2)
    {
        fprintf(stderr, "Usage: %s <TESTFILE>\n", argv[0]);
        exit(EXIT_FAILURE);
    }

    if (!(input_list_stream = fopen(argv[1], "r")))
    {
        fprintf(stderr, "ERROR: Could not open \"%s\"\n", argv[1]);
        exit(EXIT_FAILURE);
    }

    while (!feof(input_list_stream)) {  // put processes into dispatch_queue
        process = createnullPcb();
        if (fscanf(input_list_stream,"%d, %d, %d",
             &(process->arrival_time), 
             &(process->service_time),
             &(process->priority)) != 3) {
            free(process);
            continue;
        }
        process->remaining_cpu_time = process->service_time;
        process->status = PCB_INITIALIZED;
        dispatch_queue = enqPcb(dispatch_queue, process);
        n++;
    }

//  2. Get parameters (t0, t1, t2, W):
    printf("Enter t0: ");
    scanf("%d", &t0);
    if (t0 <= 0) {fprintf(stderr, "Invalid t0, defaulting to 1\n"); t0 = 1; }
    printf("\n");
    printf("Enter t1: ");
    scanf("%d", &t1);
    if (t1 <= 0) {fprintf(stderr, "Invalid t1, defaulting to 1\n"); t1 = 1; }
    printf("\n");
    printf("Enter t2: ");
    scanf("%d", &t2);
    if (t2 <= 0) {fprintf(stderr, "Invalid t2, defaulting to 1\n"); t2 = 1; }
    printf("\n");
    printf("Enter W: ");
    scanf("%d", &W);
    if (W <= 0) {fprintf(stderr, "Invalid W, defaulting to 1\n"); W = 1; }
    printf("\n");

//  3. Whenever there is a running process or either queue is not empty:
    while (current_process || dispatch_queue || l0_queue || l1_queue || l2_queue){

        // i. Unload from dispatch_queue to queues
        while (dispatch_queue && dispatch_queue->arrival_time <= timer) {
            PcbPtr arrived = deqPcb(&dispatch_queue);
            int priority = arrived->priority;
            arrived->status = PCB_READY;
            arrived->level_runtime = 0; 
            arrived->last_tail_enq_time = timer; // For starvation avoidance 
            if (priority == 0) l0_queue = enqPcb(l0_queue, arrived); 
            else if (priority == 1) l1_queue = enqPcb(l1_queue, arrived);
            else l2_queue = enqPcb(l2_queue, arrived);
        }

        // ii. Global starvation checks (evaluate once per tick, regardless of who runs)
        if (l1_queue) {
            int w1 = timer - l1_queue->last_tail_enq_time - l1_queue->level_runtime;
            if (w1 >= W) {
                l0_queue = moveAllToL0Tail(l0_queue, &l1_queue);
                l0_queue = moveAllToL0Tail(l0_queue, &l2_queue);
            }
        }
        if (l2_queue) {
            int w2 = timer - l2_queue->last_tail_enq_time - l2_queue->level_runtime;
            if (w2 >= W) {
                l0_queue = moveAllToL0Tail(l0_queue, &l2_queue);
            }
        }

        // iii. If a process is running, execute one tick and check for completition/preemption
        if (current_process){
            current_process->remaining_cpu_time--;
            current_process->level_runtime++;

            // A. If process completed its time:
            if (current_process->remaining_cpu_time == 0){
                // Terminate the process
                terminatePcb(current_process);

                // Calculate and accumulate turnaround and wait time
                turnaround_time = timer - current_process->arrival_time;
                av_turnaround_time += turnaround_time;
                av_wait_time += turnaround_time - current_process->service_time;

                // Deallocate PCB's memory
                free(current_process);
                current_process = NULL;
            } 
            // B. If it hasn't finished, check preemption rules and for time-slice completition
            else {
                // l0 
                if (current_process->priority==0){
                    // If it has consumed its time-slice it will be demoted to l1 
                    if (current_process->level_runtime == t0){
                        // Suspend and demote process
                        suspendPcb(current_process);
                        current_process->priority = 1;
                        current_process->level_runtime = 0;
                        current_process->last_tail_enq_time = timer;
                        l1_queue = enqPcb(l1_queue, current_process);
                        current_process = NULL;
                    }
                }
                // l1
                else if (current_process->priority==1){
                    // If it has used its time-slice demote it to l2
                    if (current_process->level_runtime == t1){
                        // Suspend and demote process
                        suspendPcb(current_process);
                        current_process->priority = 2;
                        current_process->level_runtime = 0;
                        current_process->last_tail_enq_time = timer;
                        l2_queue = enqPcb(l2_queue, current_process);
                        current_process = NULL;
                    }
                    // If job in l0, preempt inmediately (Note: preemption will happen if anti-starvation process)
                    else if (l0_queue){
                        // Suspend and place it in front of the queue
                        suspendPcb(current_process);
                        l1_queue = enqPcbHead(l1_queue, current_process);
                        current_process = NULL;
                    }
                }
                // l2
                else {
                    // If it has used its time-slice: round-robin to tail
                    if (current_process->level_runtime == t2){
                        // Suspend and enqueue 
                        suspendPcb(current_process);
                        current_process->level_runtime = 0;
                        current_process->last_tail_enq_time = timer;
                        l2_queue = enqPcb(l2_queue, current_process);
                        current_process = NULL;
                    }
                    // If higher-level arrival, preempt inmediately
                    else if (l0_queue || l1_queue){
                        // Suspend and place it in front of the queue
                        suspendPcb(current_process);
                        l2_queue = enqPcbHead(l2_queue, current_process);
                        current_process = NULL;
                    }
                }
            }
        }

        // iv. If there is no process running, check queues in order to start/resume a process
        if (!current_process){
            // A. Check for ready processes in order
            if (l0_queue) current_process = deqPcb(&l0_queue);
            else if (l1_queue) current_process = deqPcb(&l1_queue);
            else if (l2_queue) current_process = deqPcb(&l2_queue);
            // B. Resume or restart depending on status if a process was ready
            if (current_process) {
                if (current_process->status==PCB_SUSPENDED){
                    // Resume the process if it was suspended
                    resumePcb(current_process);
                } else {
                    // Start the process if it had never ran
                    startPcb(current_process);
                    // Add response time
                    response_time = timer - current_process->arrival_time;
                    av_response_time += response_time;
                }
            }
        }

        // v. Advance simulated time
        sleep(1);
        timer++;

    }

//  4. Print times
    av_turnaround_time /= n;
    av_wait_time /= n;
    av_response_time /= n;
    printf("Average turnaround time = %f\n", av_turnaround_time);
    printf("Average wait time = %f\n", av_wait_time);
    printf("Average response time = %f\n", av_response_time);

//  5. Terminate the dispatcher
    exit(EXIT_SUCCESS);
}