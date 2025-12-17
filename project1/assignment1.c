#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <pthread.h>
#include <unistd.h>

// DATA STRUCTURES AND GLOBAL VARIABLES

// Student structure
typedef struct {
    int id;
    int group_id;     // set by teacher after all arrive, starts being -1
} student_t;

// Room/Lab structure
typedef struct {
    int room_id;                    // also tutor id
    pthread_mutex_t mu;             // mutex to interact with this shared data
    pthread_cond_t assigned;        // teacher -> tutor: a group (or shutdown) is assigned
    pthread_cond_t all_entered;     // students -> tutor: barrier when all in
    pthread_cond_t can_leave;       // tutor -> students: lab finished, students leave
    pthread_cond_t all_left;        // students -> tutor: last one out
    int assigned_group;             // -1 = none; -2 = shutdown; other number = assigned group
    int expected;                   // number of students expected for the current group
    int in_room;                    // current number of students inside
} room_t;

// User inputs
int N, M, K, T;

// People and groups
student_t *students;         // Array of students
int *students_per_group;     // size M
int *group_room;             // map group -> room when called; -1 if not yet called (Teacher, student communication)

// Arrival and assignment
pthread_mutex_t arrive_mu = PTHREAD_MUTEX_INITIALIZER;           // Mutex for this shared data critical section
pthread_cond_t  class_full = PTHREAD_COND_INITIALIZER;           // Conditional variable for the teacher to know all students arrived
pthread_cond_t  groups_assigned = PTHREAD_COND_INITIALIZER;      // Conditional variable for students to wait until teacher assigns group
pthread_cond_t  ack_group_assigned = PTHREAD_COND_INITIALIZER;   // Conditional variable for teacher to wait students acknowledge their group
int arrived = 0;                                                 // students who printed arrival
int assigned_flag = 0;                                           // teacher finished assigning groups
int ack_count = 0;                                               // students who acknowledged they know their group

// Random room assignment helper
int *group_slots; // remaining capacity per group

// Room scheduling: Teacher <-> Tutor + FIFO queue
room_t *rooms;                              // size K
pthread_mutex_t queue_mu = PTHREAD_MUTEX_INITIALIZER;
pthread_cond_t  queue_not_empty = PTHREAD_COND_INITIALIZER;
int *ready_rooms;                           // circular FIFO of available room ids (size K)
int q_head = 0, q_tail = 0, q_count = 0;    // queue indices

// Group call signaling
pthread_mutex_t call_mu = PTHREAD_MUTEX_INITIALIZER;
pthread_cond_t *group_called; // array of M condition variables, one per group

// Completition tracking for teacher to shut down tutors correctly
pthread_mutex_t left_mu = PTHREAD_MUTEX_INITIALIZER;
pthread_cond_t  all_students_done = PTHREAD_COND_INITIALIZER;   // Teacher waits for all students to leave to tell tutors to leave
int left_students = 0;                                          // increments when any student fully exits room

// Completition tracking for teacher to leave after all tutors leave
pthread_mutex_t left_tutors_mu = PTHREAD_MUTEX_INITIALIZER;
pthread_cond_t all_tutors_done = PTHREAD_COND_INITIALIZER;
int left_tutors = 0; // increments when any tutor fully exists room

// HELPERS:

// Builds the group_slots array which has the number of students per group
void build_group_slots(int N, int M) {
    group_slots = malloc(M * sizeof(int));
    if (!group_slots) { fprintf(stderr, "Error allocating group_slots array"); exit(1); }
    int base = N / M, extra = N % M;
    for (int g = 0; g < M; g++) group_slots[g] = base + (g < extra ? 1 : 0);
}

// Picks a random group id which still has slots left
int pick_random_group_with_slots() {
    int available = 0;
    for (int g = 0; g < M; g++) if (group_slots[g] > 0) available++;
    if (!available) return -1;
    int k = rand() % available;
    for (int g = 0; g < M; g++) {
        if (group_slots[g] > 0) {
            if (k == 0) return g;
            k--;
        }
    }
    return -1;
}

// Pick a random time between [T/2, T] only considers integer time
int pick_random_time(){
    if (T==1) return 1;
    int newT = (rand() % T) + 1;
    if (newT < T/2) newT+=T/2;
    return newT;
}

// HELPER QUEUE

void queue_push(int room_id) {
    ready_rooms[q_tail] = room_id;
    q_tail = (q_tail + 1) % K;
    q_count++;
}

int queue_pop() {
    int rid = ready_rooms[q_head];
    q_head = (q_head + 1) % K;
    q_count--;
    return rid;
}

// THREAD ROUTINES

void* teacher_routine(void *arg);
void* student_routine(void *arg);
void* tutor_routine(void *arg);

// MAIN:

int main(void) {
    // Random initializer
    srand((unsigned)time(NULL));

    // Get input (N,M,K,T)
    printf("N (students): ");
    if (scanf("%d", &N) != 1) return 1;
    printf("M (groups): ");
    if (scanf("%d", &M) != 1) return 1;
    printf("K (lab rooms/tutors): ");
    if (scanf("%d", &K) != 1) return 1;
    printf("T (max seconds per group): ");
    if (scanf("%d", &T) != 1) return 1;
    printf("\n");

    // Check for not supported values (N,M,K,T = 0 or N,M,K,T<0)
    if (N <= 0 || M <= 0 || K <= 0 || T <= 0){
        printf("Invalid input value (N,M,K,T must be positive)\n");
        printf("Main thread: All students have completed their lab exercises. This is the end of simulation.\n");
        return 0;
    }

    // Check if there are more groups than students
    if (M>N){
        printf("The number of groups is higher than the number of students, this will be adjusted so that num_groups=num_students\n");
        printf("\n");
        M = N;
    }

    // Allocate memory 
    students = calloc(N, sizeof(student_t));
    if (!students) { fprintf(stderr, "Error allocating memory for students array"); exit(1); }
    students_per_group = calloc(M, sizeof(int));
    if (!students_per_group) { fprintf(stderr, "Error allocating memory for students_per_group array"); exit(1); }
    group_room = malloc(M * sizeof(int));
    if (!group_room) { fprintf(stderr, "Error allocating memory for group_room array"); exit(1); }
    for (int g = 0; g < M; g++) group_room[g] = -1; // Initialize as -1 (Groups not yet called)

    // Allocate memory for cond variables array for group call signaling
    group_called = malloc(M * sizeof(pthread_cond_t));
    if (!group_called) { fprintf(stderr, "Error allocating memory for group_called array"); exit(1); }
    for (int g = 0; g < M; g++) pthread_cond_init(&group_called[g], NULL); // Initialize

    // Allocate memory for room/tutor structure. Initialize rooms as well.
    rooms = calloc(K, sizeof(room_t));
    if (!rooms) { fprintf(stderr, "Error allocating rooms array"); exit(1); }
    for (int r = 0; r < K; r++) {
        rooms[r].room_id = r;
        rooms[r].assigned_group = -1;
        rooms[r].expected = 0;
        rooms[r].in_room = 0;
        pthread_mutex_init(&rooms[r].mu, NULL);
        pthread_cond_init(&rooms[r].assigned, NULL);
        pthread_cond_init(&rooms[r].all_entered, NULL);
        pthread_cond_init(&rooms[r].can_leave, NULL);
        pthread_cond_init(&rooms[r].all_left, NULL);
    }

    // Initialize queue
    ready_rooms = malloc(K * sizeof(int));
    if (!ready_rooms) { fprintf(stderr, "Error allocating ready_rooms array"); exit(1); }

    // Thread variables
    pthread_t teacher;
    pthread_t *student_threads = malloc(N * sizeof(pthread_t));
    pthread_t *tutor_threads   = malloc(K * sizeof(pthread_t));
    if (!student_threads || !tutor_threads) { fprintf(stderr, "Error allocating memory for threads arrays"); exit(1); }

    // Initialize values for students array
    for (int i = 0; i < N; i++) {
        students[i].id = i;
        students[i].group_id = -1;
    }

    // Start tutors
    int rids[K];
    for (int r = 0; r < K; r++) {
        rids[r] = r;
        if (pthread_create(&tutor_threads[r], NULL, tutor_routine, (void*) &rids[r])) {
            fprintf(stderr, "Error creating tutor thread %d\n", r); exit(1);
        }
    }

    // Start teacher
    if (pthread_create(&teacher, NULL, teacher_routine, NULL)) {
        fprintf(stderr, "Error creating teacher thread\n"); exit(1);
    }

    // Start students
    for (int i = 0; i < N; i++) {
        if (pthread_create(&student_threads[i], NULL, student_routine, (void*)&students[i])) {
            fprintf(stderr, "Error creating student thread %d\n", i); exit(1);
        }
    }

    // Join students
    for (int i = 0; i < N; i++) pthread_join(student_threads[i], NULL);
    // Join teacher
    pthread_join(teacher, NULL);
    // Join tutors
    for (int r = 0; r < K; r++) pthread_join(tutor_threads[r], NULL);

    // Deallocate memory
    free(students);
    free(students_per_group);
    free(group_room);
    free(group_slots);
    free(ready_rooms);
    free(student_threads);
    free(tutor_threads);

    // Destroy mutex related with rooms
    for (int g = 0; g < M; g++) pthread_cond_destroy(&group_called[g]);
    for (int r = 0; r < K; r++) {
        pthread_mutex_destroy(&rooms[r].mu);
        pthread_cond_destroy(&rooms[r].assigned);
        pthread_cond_destroy(&rooms[r].all_entered);
        pthread_cond_destroy(&rooms[r].can_leave);
        pthread_cond_destroy(&rooms[r].all_left);
    }
    free(rooms);

    // Destroy all the other mutex and cond variables
    pthread_mutex_destroy(&arrive_mu);
    pthread_mutex_destroy(&queue_mu);
    pthread_mutex_destroy(&call_mu);
    pthread_mutex_destroy(&left_mu);
    pthread_mutex_destroy(&left_tutors_mu);
    pthread_cond_destroy(&class_full);
    pthread_cond_destroy(&groups_assigned);
    pthread_cond_destroy(&ack_group_assigned);
    pthread_cond_destroy(&queue_not_empty);
    pthread_cond_destroy(&all_students_done);
    pthread_cond_destroy(&all_tutors_done);

    printf("Main thread: All students have completed their lab exercises. This is the end of simulation.\n");
    return 0;
}

// TEACHER THREAD ROUTINE

void* teacher_routine(void *arg) {
    printf("Teacher: I'm waiting for all students to arrive.\n");

    // Wait for students to arrive
    pthread_mutex_lock(&arrive_mu);
    while (arrived < N) pthread_cond_wait(&class_full, &arrive_mu);
    printf("\n");
    printf("Teacher: All students have arrived. I start to assign group ids to students.\n");

    // Randomly assign each student to a group
    build_group_slots(N, M);
    for (int i = 0; i < N; i++) {
        int g = pick_random_group_with_slots();
        if (g==-1){fprintf(stderr,"Problem assigning group in teacher routine, student %d doesn't have group", i); exit(1);}
        students[i].group_id = g;
        group_slots[g]--;
        printf("Teacher: student %d is in group %d.\n", i, g);
    }

    // Let students know assignments are done; wait for their ack
    assigned_flag = 1;
    pthread_cond_broadcast(&groups_assigned);
    while (ack_count < N) pthread_cond_wait(&ack_group_assigned, &arrive_mu); // Wait for students ack 
    printf("\n");
    pthread_mutex_unlock(&arrive_mu);

    // Build students_per_group array, this will be used to determine how many students get into a room/lab
    students_per_group = calloc(M, sizeof(int));
    for (int i = 0; i < N; i++) students_per_group[students[i].group_id]++;

    // Schedule groups in natural order 0..M-1, using FIFO room availability
    for (int g = 0; g < M; g++) {

        // First wait for queue to be filled by a tutor
        pthread_mutex_lock(&queue_mu);
        while (q_count == 0) {
            printf("Teacher: I'm waiting for lab rooms to become available.\n");
            pthread_cond_wait(&queue_not_empty, &queue_mu);
        }
        int rid = queue_pop();
        pthread_mutex_unlock(&queue_mu);

        // Bind group->room and wake the tutor
        pthread_mutex_lock(&rooms[rid].mu);
        rooms[rid].assigned_group = g;
        rooms[rid].expected = students_per_group[g];
        rooms[rid].in_room = 0;
        pthread_mutex_unlock(&rooms[rid].mu);

        // Array used for communication between teacher and students
        pthread_mutex_lock(&call_mu);
        group_room[g] = rid;
        pthread_mutex_unlock(&call_mu);

        // Announce to tutor
        pthread_mutex_lock(&rooms[rid].mu);
        pthread_cond_signal(&rooms[rid].assigned);
        pthread_mutex_unlock(&rooms[rid].mu);

        printf("Teacher: The lab %d is now available. Students in group %d can enter the room and start your lab exercise.\n", rid, g);

        // Announce to students
        pthread_mutex_lock(&call_mu);
        pthread_cond_broadcast(&group_called[g]);
        pthread_mutex_unlock(&call_mu);
    }

    // Wait until all students fully leave the labs
    pthread_mutex_lock(&left_mu);
    while (left_students < N) pthread_cond_wait(&all_students_done, &left_mu);
    pthread_mutex_unlock(&left_mu);

    // No students waiting. Tell ready tutors they can leave
    for (int k = 0; k < K; k++) {
        pthread_mutex_lock(&queue_mu);
        while (q_count == 0) {
            // This should be quick: rooms become available after last group left
            pthread_cond_wait(&queue_not_empty, &queue_mu);
        }
        int rid = queue_pop();
        pthread_mutex_unlock(&queue_mu);

        printf("Teacher: There are no students waiting. Tutor %d, you can go home now.\n", rid);
        pthread_mutex_lock(&rooms[rid].mu);
        rooms[rid].assigned_group = -2; // shutdown signal
        pthread_cond_signal(&rooms[rid].assigned);
        pthread_mutex_unlock(&rooms[rid].mu);
    }

    // Wait for all tutors to leave before leaving
    pthread_mutex_lock(&left_tutors_mu);
    while (left_tutors<K) pthread_cond_wait(&all_tutors_done, &left_tutors_mu);
    printf("Teacher: All students and tutors are left. I can now go home.\n");
    printf("\n");
    pthread_mutex_unlock(&left_tutors_mu);

    return NULL;
}

// STUDENT THREAD

void* student_routine(void *arg) {
    // Get student details
    student_t* me = (student_t*)arg;

    printf("Student %d: I have arrived and wait for being assigned to a group.\n", me->id);

    // Wait for teacher to assign group id and signal teacher if all students have arrived
    pthread_mutex_lock(&arrive_mu);
    arrived++;
    if (arrived == N) pthread_cond_signal(&class_full); // Signal teacher
    while (!assigned_flag) pthread_cond_wait(&groups_assigned, &arrive_mu); // Wait for group assignment
    printf("Student %d: OK, I'm in group %d and waiting for my turn to enter a lab room.\n", me->id, me->group_id);
    ack_count++;
    if (ack_count == N) pthread_cond_signal(&ack_group_assigned);
    pthread_mutex_unlock(&arrive_mu);

    // Wait until teacher calls my group and tells me which room to enter
    int rid;
    pthread_mutex_lock(&call_mu);
    while (group_room[me->group_id] == -1) pthread_cond_wait(&group_called[me->group_id], &call_mu);
    rid = group_room[me->group_id];
    pthread_mutex_unlock(&call_mu);

    printf("Student %d in group %d: My group is called. I will enter the lab room %d now.\n", me->id, me->group_id, rid);

    // Enter the room and participate in the group barrier
    pthread_mutex_lock(&rooms[rid].mu);
    rooms[rid].in_room++;
    if (rooms[rid].in_room == rooms[rid].expected) {
        pthread_cond_signal(&rooms[rid].all_entered);
    }

    // Wait for tutor to finish the exercise
    pthread_cond_wait(&rooms[rid].can_leave, &rooms[rid].mu);
    printf("Student %d in group %d: Thanks Tutor %d. Bye!\n", me->id, me->group_id, rid);

    // Leave room and signal if all left
    rooms[rid].in_room--;
    if (rooms[rid].in_room == 0) pthread_cond_signal(&rooms[rid].all_left);
    pthread_mutex_unlock(&rooms[rid].mu);

    // Count global completion (For teacher and tutor leaving)
    pthread_mutex_lock(&left_mu);
    left_students++;
    if (left_students == N) pthread_cond_signal(&all_students_done);
    pthread_mutex_unlock(&left_mu);

    return NULL;
}

// TUTOR THREAD

void* tutor_routine(void *arg) {
    int rid = *(int*)arg;

    while (1) {
        // Announce room availability to teacher (FIFO)
        pthread_mutex_lock(&queue_mu);
        queue_push(rid);
        pthread_cond_signal(&queue_not_empty);
        pthread_mutex_unlock(&queue_mu);

        printf("Tutor %d: The lab room %d is vacated and ready for one group.\n", rid, rid);

        // Wait for assignment or shutdown
        pthread_mutex_lock(&rooms[rid].mu);
        while (rooms[rid].assigned_group == -1) {
            pthread_cond_wait(&rooms[rid].assigned, &rooms[rid].mu);
        }

        if (rooms[rid].assigned_group == -2) { // If shutdown (Can leave)
            pthread_mutex_unlock(&rooms[rid].mu);
            pthread_mutex_lock(&left_tutors_mu);
            printf("Tutor %d: Thanks Teacher. Bye!\n", rid);
            left_tutors++;
            if (left_tutors==K) pthread_cond_signal(&all_tutors_done);
            pthread_mutex_unlock(&left_tutors_mu);
            return NULL;
        }

        int g = rooms[rid].assigned_group;
        int expected = rooms[rid].expected;

        // Wait until all students in the group have entered
        while (rooms[rid].in_room < expected) {
            pthread_cond_wait(&rooms[rid].all_entered, &rooms[rid].mu);
        }
        printf("Tutor %d: All students in group %d have entered the room %d. You can start your exercise now.\n", rid, g, rid);
        pthread_mutex_unlock(&rooms[rid].mu);

        // Simulate work: random duration in [T/2, T]
        int tdur = pick_random_time();
        sleep(tdur);

        // Let them leave; wait until last student exits
        pthread_mutex_lock(&rooms[rid].mu);
        printf("Tutor %d: Students in group %d have completed the lab exercise in %d units of time. You may leave this room now.\n", rid, g, tdur);
        pthread_cond_broadcast(&rooms[rid].can_leave);
        while (rooms[rid].in_room > 0) pthread_cond_wait(&rooms[rid].all_left, &rooms[rid].mu);

        // Reset the room for next group
        rooms[rid].assigned_group = -1;
        rooms[rid].expected = 0;
        pthread_mutex_unlock(&rooms[rid].mu);
        // loop back to advertise availability again
    }
}