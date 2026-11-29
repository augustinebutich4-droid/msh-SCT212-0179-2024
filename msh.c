
#define _POSIX_C_SOURCE 200809L

#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>

#define MAX_ARGS 256

static volatile sig_atomic_t foreground_pid = -1;

static void shell_sigint(int signo)
{
    (void)signo;

    if (foreground_pid > 0)
        kill((pid_t)foreground_pid, SIGINT);
}

static int status_code(int status)
{
    if (WIFEXITED(status))
        return WEXITSTATUS(status);

    if (WIFSIGNALED(status))
        return 128 + WTERMSIG(status);

    return 1;
}

static void reap_background(void)
{
    int status;
    pid_t pid;

    while ((pid = waitpid(-1, &status, WNOHANG)) > 0) {
        fprintf(stderr, "[msh] background process %ld finished\n",
                (long)pid);
    }
}

static void print_help(void)
{
    puts("msh - Minimal Shell");
    puts("Built-in commands:");
    puts("  cd [directory]  Change directory");
    puts("  help            Display help");
    puts("  exit            Exit the shell");
    puts("External commands are supported.");
    puts("Use & to run commands in the background.");
    puts("Use > filename for output redirection.");
}

int main(void)
{
    char *line = NULL;
    size_t capacity = 0;
    ssize_t length;
    int last_status = 0;

    struct sigaction sa;
    memset(&sa, 0, sizeof(sa));

    sa.sa_handler = shell_sigint;
    sigemptyset(&sa.sa_mask);

    if (sigaction(SIGINT, &sa, NULL) == -1) {
        perror("msh: sigaction");
        return EXIT_FAILURE;
    }

    for (;;) {
        char *argv[MAX_ARGS];
        char *saveptr = NULL;
        char *token;
        char *output_file = NULL;
        int argc = 0;
        int background = 0;

        reap_background();

        printf("msh[%d]> ", last_status);
        fflush(stdout);

        length = getline(&line, &capacity, stdin);

        if (length == -1) {
            if (errno == EINTR) {
                clearerr(stdin);
                continue;
            }

            if (feof(stdin)) {
                putchar('\n');
                break;
            }

            perror("msh: getline");
            last_status = 1;
            clearerr(stdin);
            continue;
        }

        token = strtok_r(line, " \t\r\n", &saveptr);

        while (token != NULL && argc < MAX_ARGS - 1) {

            if (strcmp(token, ">") == 0) {
                token = strtok_r(NULL, " \t\r\n", &saveptr);

                if (token == NULL) {
                    fprintf(stderr,
                            "msh: expected filename after >\n");
                    last_status = 2;
                    argc = 0;
                    break;
                }

                output_file = token;
            } else {
                argv[argc++] = token;
            }

            token = strtok_r(NULL, " \t\r\n", &saveptr);
        }

        argv[argc] = NULL;

        if (argc == 0)
            continue;

        if (strcmp(argv[argc - 1], "&") == 0) {
            background = 1;
            argv[--argc] = NULL;

            if (argc == 0)
                continue;
        }

        /* Built-in: exit */
        if (strcmp(argv[0], "exit") == 0) {
            free(line);
            return last_status;
        }

        /* Built-in: help */
        if (strcmp(argv[0], "help") == 0) {
            print_help();
            last_status = 0;
            continue;
        }

        /* Built-in: cd */
        if (strcmp(argv[0], "cd") == 0) {
            const char *destination;

            if (argc > 2) {
                fprintf(stderr,
                        "msh: cd: too many arguments\n");
                last_status = 2;
                continue;
            }

            destination = (argc == 1)
                          ? getenv("HOME")
                          : argv[1];

            if (destination == NULL) {
                fprintf(stderr,
                        "msh: cd: HOME is not set\n");
                last_status = 1;
            } else if (chdir(destination) == -1) {
                perror("msh: cd");
                last_status = 1;
            } else {
                last_status = 0;
            }

            continue;
        }

        /* Create a child process */
        {
            pid_t pid = fork();

            if (pid == -1) {
                perror("msh: fork");
                last_status = 1;
                continue;
            }

            if (pid == 0) {
                struct sigaction child_sa;

                /* Restore default Ctrl-C handling */
                memset(&child_sa, 0, sizeof(child_sa));
                child_sa.sa_handler = SIG_DFL;
                sigemptyset(&child_sa.sa_mask);
                sigaction(SIGINT, &child_sa, NULL);

                /* Output redirection */
                if (output_file != NULL) {
                    int fd = open(output_file,
                                  O_WRONLY | O_CREAT | O_TRUNC,
                                  0644);

                    if (fd == -1) {
                        perror("msh: open");
                        _exit(1);
                    }

                    if (dup2(fd, STDOUT_FILENO) == -1) {
                        perror("msh: dup2");
                        close(fd);
                        _exit(1);
                    }

                    close(fd);
                }

                /* Replace child with requested program */
                execvp(argv[0], argv);

                if (errno == ENOENT) {
                    fprintf(stderr,
                            "msh: %s: command not found\n",
                            argv[0]);
                } else {
                    perror("msh: execvp");
                }

                _exit(errno == ENOENT ? 127 : 126);
            }

            /* Parent process */
            if (background) {
                printf("[msh] started background pid %ld\n",
                       (long)pid);
                last_status = 0;
            } else {
                int child_status;
                pid_t result;

                foreground_pid = (sig_atomic_t)pid;

                do {
                    result = waitpid(pid, &child_status, 0);
                } while (result == -1 && errno == EINTR);

                foreground_pid = -1;

                if (result == -1) {
                    perror("msh: waitpid");
                    last_status = 1;
                } else {
                    last_status = status_code(child_status);
                }
            }
        }
    }

    free(line);
    reap_background();

    return last_status;
}
