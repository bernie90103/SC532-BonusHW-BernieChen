#define _POSIX_C_SOURCE 200809L

#include <errno.h>
#include <pthread.h>
#include <semaphore.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#define PRODUCER_COUNT 10
#define CONSUMER_COUNT 20
#define NUMBERS_PER_PRODUCER 500
#define NUMBERS_PER_CONSUMER 250
#define MIN_RANDOM 0
#define MAX_RANDOM 1000
#define OUTPUT_FILE "bonus_output.txt"

/* Arguments passed to each producer thread in the parent process. */
struct producer_arg {
    int id;
    int write_fd;
};

/* Arguments passed to each consumer thread in the child process. */
struct consumer_arg {
    int id;
    int read_fd;
    long long *sums;
};

/* Semaphores serialize pipe access from multiple threads. */
static sem_t write_sem;
static sem_t read_sem;

/* The mutex keeps progress messages from overlapping on the terminal. */
static pthread_mutex_t print_mutex = PTHREAD_MUTEX_INITIALIZER;

/* This flag is changed only by the SIGUSR1 handler in the child process. */
static volatile sig_atomic_t start_reading = 0;

static void handle_start_signal(int signo)
{
    /* Signal handler for the graduate requirement. */
    (void)signo;
    start_reading = 1;
}

static void die(const char *message)
{
    perror(message);
    exit(EXIT_FAILURE);
}

static void write_full(int fd, const void *buffer, size_t size)
{
    /* Keep writing until the complete integer has been sent to the pipe. */
    const char *ptr = buffer;
    size_t remaining = size;

    while (remaining > 0) {
        ssize_t written = write(fd, ptr, remaining);

        if (written < 0) {
            if (errno == EINTR) {
                continue;
            }
            die("write");
        }

        ptr += written;
        remaining -= (size_t)written;
    }
}

static void read_full(int fd, void *buffer, size_t size)
{
    /* Keep reading until one complete integer has been received. */
    char *ptr = buffer;
    size_t remaining = size;

    while (remaining > 0) {
        ssize_t bytes_read = read(fd, ptr, remaining);

        if (bytes_read < 0) {
            if (errno == EINTR) {
                continue;
            }
            die("read");
        }

        if (bytes_read == 0) {
            fprintf(stderr, "Unexpected end of pipe.\n");
            exit(EXIT_FAILURE);
        }

        ptr += bytes_read;
        remaining -= (size_t)bytes_read;
    }
}

static void shuffle_numbers(int numbers[], int size, unsigned int *seed)
{
    /* Fisher-Yates shuffle creates a random order without duplicates. */
    int i;

    for (i = size - 1; i > 0; i--) {
        int j = rand_r(seed) % (i + 1);
        int temp = numbers[i];
        numbers[i] = numbers[j];
        numbers[j] = temp;
    }
}

static void *producer_thread(void *arg)
{
    /* Each producer generates 500 unique values and writes them to the pipe. */
    struct producer_arg *producer = arg;
    int pool[MAX_RANDOM - MIN_RANDOM + 1];
    int pool_size = MAX_RANDOM - MIN_RANDOM + 1;
    unsigned int seed;
    int i;

    seed = (unsigned int)time(NULL) ^ (unsigned int)getpid() ^ (producer->id * 7919U);

    for (i = 0; i < pool_size; i++) {
        /* Build the full 0-1000 value pool before shuffling. */
        pool[i] = MIN_RANDOM + i;
    }

    shuffle_numbers(pool, pool_size, &seed);

    for (i = 0; i < NUMBERS_PER_PRODUCER; i++) {
        /* Only one producer writes to the shared pipe at a time. */
        sem_wait(&write_sem);
        write_full(producer->write_fd, &pool[i], sizeof(pool[i]));
        sem_post(&write_sem);

        if ((i + 1) % 100 == 0) {
            /* Protect progress output so lines remain readable. */
            pthread_mutex_lock(&print_mutex);
            printf("Producer %d progress: %d/%d numbers written\n",
                   producer->id, i + 1, NUMBERS_PER_PRODUCER);
            pthread_mutex_unlock(&print_mutex);
        }
    }

    pthread_mutex_lock(&print_mutex);
    printf("Producer %d completed on thread %lu\n",
           producer->id, (unsigned long)pthread_self());
    pthread_mutex_unlock(&print_mutex);

    return NULL;
}

static void *consumer_thread(void *arg)
{
    /* Each consumer reads 250 integers and stores its own sum. */
    struct consumer_arg *consumer = arg;
    long long sum = 0;
    int i;

    for (i = 0; i < NUMBERS_PER_CONSUMER; i++) {
        int value;

        /* Only one consumer reads from the shared pipe at a time. */
        sem_wait(&read_sem);
        read_full(consumer->read_fd, &value, sizeof(value));
        sem_post(&read_sem);

        sum += value;
    }

    consumer->sums[consumer->id] = sum;
    return NULL;
}

static void run_parent(int write_fd, pid_t child_pid)
{
    /* Parent process owns the producer threads and the pipe write end. */
    pthread_t producers[PRODUCER_COUNT];
    struct producer_arg args[PRODUCER_COUNT];
    int i;

    if (sem_init(&write_sem, 0, 1) != 0) {
        die("sem_init");
    }

    for (i = 0; i < PRODUCER_COUNT; i++) {
        /* Start the ten producer threads required by the assignment. */
        args[i].id = i;
        args[i].write_fd = write_fd;

        if (pthread_create(&producers[i], NULL, producer_thread, &args[i]) != 0) {
            fprintf(stderr, "Failed to create producer thread %d\n", i);
            exit(EXIT_FAILURE);
        }
    }

    for (i = 0; i < PRODUCER_COUNT; i++) {
        /* Wait until every producer has generated and written its numbers. */
        pthread_join(producers[i], NULL);
    }

    /* Notify the child that it may begin reading from the pipe. */
    if (kill(child_pid, SIGUSR1) != 0) {
        die("kill");
    }

    close(write_fd);
    sem_destroy(&write_sem);
}

static void wait_for_parent_signal(sigset_t *old_mask)
{
    /* The child waits here until the parent sends SIGUSR1. */
    while (!start_reading) {
        sigsuspend(old_mask);
    }

    if (sigprocmask(SIG_SETMASK, old_mask, NULL) != 0) {
        die("sigprocmask");
    }
}

static void redirect_stdout_to_file(const char *filename)
{
    /* Use standard output redirection for the required output file. */
    FILE *file = freopen(filename, "w", stdout);

    if (file == NULL) {
        die("freopen");
    }
}

static void run_child(int read_fd, sigset_t *old_mask)
{
    /* Child process owns the consumer threads and the pipe read end. */
    pthread_t consumers[CONSUMER_COUNT];
    struct consumer_arg args[CONSUMER_COUNT];
    long long sums[CONSUMER_COUNT];
    long long total = 0;
    double average;
    int i;

    /* Graduate requirement: do not read before the parent sends SIGUSR1. */
    wait_for_parent_signal(old_mask);

    if (sem_init(&read_sem, 0, 1) != 0) {
        die("sem_init");
    }

    for (i = 0; i < CONSUMER_COUNT; i++) {
        /* Start the twenty consumer threads required by the assignment. */
        args[i].id = i;
        args[i].read_fd = read_fd;
        args[i].sums = sums;

        if (pthread_create(&consumers[i], NULL, consumer_thread, &args[i]) != 0) {
            fprintf(stderr, "Failed to create consumer thread %d\n", i);
            exit(EXIT_FAILURE);
        }
    }

    for (i = 0; i < CONSUMER_COUNT; i++) {
        /* Collect each thread sum before calculating the final average. */
        pthread_join(consumers[i], NULL);
        total += sums[i];
    }

    average = (double)total / CONSUMER_COUNT;

    /* The report file is written through stdout after this redirection. */
    redirect_stdout_to_file(OUTPUT_FILE);

    printf("Consumer thread sums:\n");
    for (i = 0; i < CONSUMER_COUNT; i++) {
        printf("Consumer %d sum: %lld\n", i, sums[i]);
    }
    printf("Average of consumer sums: %.2f\n", average);

    close(read_fd);
    sem_destroy(&read_sem);
}

int main(void)
{
    /* Main creates the pipe, forks the child, and coordinates both processes. */
    int pipe_fd[2];
    pid_t child_pid;
    int status;
    struct sigaction action;
    sigset_t block_mask;
    sigset_t old_mask;

    /* Block SIGUSR1 before fork so the child cannot miss the signal. */
    sigemptyset(&block_mask);
    sigaddset(&block_mask, SIGUSR1);
    if (sigprocmask(SIG_BLOCK, &block_mask, &old_mask) != 0) {
        die("sigprocmask");
    }

    if (pipe(pipe_fd) != 0) {
        die("pipe");
    }

    /* The parent and child inherit both ends of the pipe after fork. */
    child_pid = fork();
    if (child_pid < 0) {
        die("fork");
    }

    if (child_pid == 0) {
        /* Child installs the SIGUSR1 handler before waiting to read. */
        memset(&action, 0, sizeof(action));
        action.sa_handler = handle_start_signal;
        sigemptyset(&action.sa_mask);

        if (sigaction(SIGUSR1, &action, NULL) != 0) {
            die("sigaction");
        }

        /* Child only needs the read end of the pipe. */
        close(pipe_fd[1]);
        run_child(pipe_fd[0], &old_mask);
        return EXIT_SUCCESS;
    }

    /* Parent only needs the write end of the pipe. */
    close(pipe_fd[0]);
    run_parent(pipe_fd[1], child_pid);

    /* Reap the child process to avoid leaving a zombie process. */
    if (waitpid(child_pid, &status, 0) < 0) {
        die("waitpid");
    }

    if (!WIFEXITED(status) || WEXITSTATUS(status) != 0) {
        fprintf(stderr, "Child process failed.\n");
        return EXIT_FAILURE;
    }

    printf("Parent process finished. Results were written to %s\n", OUTPUT_FILE);
    return EXIT_SUCCESS;
}
