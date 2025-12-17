/* PCB include header file for MLQD dispatcher */

#ifndef FCFS_PCB
#define FCFS_PCB

/* Include files */
#include <stdio.h>
#include <stdlib.h>
#include <signal.h>
#include <sys/wait.h>
#include <sys/types.h>
#include <unistd.h>

#ifndef FALSE
#define FALSE 0
#endif

#ifndef TRUE
#define TRUE 1
#endif

/* Process Management Definitions *****************************/
#define PCB_UNINITIALIZED 0
#define PCB_INITIALIZED 1
#define PCB_READY 2
#define PCB_RUNNING 3
#define PCB_SUSPENDED 4
#define PCB_TERMINATED 5

/* Custom Data Types */
struct pcb {
    pid_t pid;
    char * args[3];
    int arrival_time;
    int service_time;
    int remaining_cpu_time;
    int status;
    int priority;           // priority of the process
    int level_runtime;      // time already consumed at the CURRENT level
    int last_tail_enq_time; // when the pcb was last enqueued
    struct pcb * next;    
};

typedef struct pcb Pcb;
typedef Pcb * PcbPtr;

/* Function Prototypes */
PcbPtr startPcb(PcbPtr);
PcbPtr terminatePcb(PcbPtr);
PcbPtr printPcb(PcbPtr);
void   printPcbHdr(void);
PcbPtr createnullPcb();
PcbPtr enqPcb(PcbPtr, PcbPtr);
PcbPtr deqPcb(PcbPtr*);
PcbPtr suspendPcb(PcbPtr);
PcbPtr resumePcb(PcbPtr);
PcbPtr enqPcbHead(PcbPtr, PcbPtr);
PcbPtr moveAllToL0Tail(PcbPtr l0, PcbPtr *src);

#endif