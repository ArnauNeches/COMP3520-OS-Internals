# Assignment 2 – Multi-Level Queue Dispatcher

This project implements a **Multi-Level Queue (MLQ) CPU scheduler** for a uniprocessor system, extending a basic dispatcher into a full priority-based scheduling simulation.

## Key Concepts

- CPU scheduling policies
- Multi-level ready queues
- Preemption and time quantums
- Starvation prevention via priority boosting
- Turnaround, waiting, and response time analysis

## Scheduler Design

The dispatcher maintains:
- One **job dispatch queue**
- Three **ready queues** (Level 0, Level 1, Level 2)

Scheduling behavior:
- **Level 0:** FCFS with time quantum `t0`
- **Level 1:** FCFS with preemption and time quantum `t1`
- **Level 2:** Round Robin with time quantum `t2`
- **Starvation prevention:** Priority boosting after waiting time `W`

The scheduler always selects the highest-priority runnable job.