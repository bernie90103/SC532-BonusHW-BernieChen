# Bonus HW

This project implements the graduate version of the bonus homework using C
processes, POSIX threads, pipes, semaphores, mutexes, file output, and signals.

## Files

- `bonus_hw.c`: C source code.
- `Makefile`: Build, run, clean, and zip commands.
- `REPORT.md`: Project report and AI tool usage documentation.
- `bonus_output.txt`: Generated output file after running the program.

## Compile

```sh
make
```

## Run

```sh
make run
```

The parent process prints producer progress to the terminal. The child process
writes the consumer sums and the average of those sums to `bonus_output.txt`.

## Clean

```sh
make clean
```

## Create ZIP

```sh
make zip
```

This creates `bonusHW.zip` inside this directory for Canvas submission.
