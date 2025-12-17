# Assignment 1 – Thread Synchronization Simulation

This project implements a multithreaded simulation of a group lab exercise scenario, focusing on **thread synchronization and coordination**.

The system models interactions between a **teacher**, multiple **tutors**, and multiple **students**, ensuring correct sequencing and resource allocation under concurrency constraints.

## Problem Overview

- Students arrive and are assigned to groups by a teacher thread
- Groups enter lab rooms only when called and when rooms are available
- Tutors manage lab rooms and notify the teacher upon completion
- Strict ordering rules and synchronization constraints must be respected