#include <stdio.h>
#include <unistd.h>
#include <sys/types.h>
#include <wait.h>
#include <stdlib.h>
#include <string.h>
#include <signal.h>
#include <errno.h>
#include <fcntl.h>

#define BSIZE 256
#define MAX_ARGS 10
#define MAX_COMMANDS 10

struct command {
        char *args[MAX_ARGS];
        char *inputFile;
        char *outputFile;
};

typedef struct command Command;

// Function prototypes
void sigint_handler(int sig);
int parseCommands(char *buffer, Command commands[]);
int redirectInput(char *inputFile);
int redirectOutput(char *outputFile);
int executePipeline(Command commands[], int cmdNum);
int isInternalCommand(Command command);
int executeInternalCommand(Command command);
void debugPrint(char **args, char *inputFile, char *outputFile);
void testPrint(Command commands[], int cmdNum);

/***********************************************************************
 * This starter shell implements a simple shell that implements:
 * 
 * (1) An internal EXIT command that exits the shell.
 * (2) Executes an external program with command line arguments
 * 
 ***********************************************************************/
int main(int argc, char *argv[]){
    char buffer[BSIZE];

    //Set up the SIGINT handler
    struct sigaction sa = {0};
    sa.sa_handler = sigint_handler;
    sigemptyset(&sa.sa_mask);
    sa.sa_flags = 0;
    sigaction(SIGINT, &sa, NULL);

    while(1){
        printf("shell> ");
        fflush(stdout);
        if (fgets(buffer,BSIZE,stdin) == NULL) {
            if (feof(stdin)) {
                break;
            }

            if (ferror(stdin)) {
                if (errno == EINTR) {
                    clearerr(stdin);
                    continue; // Interrupted by signal, prompt again
                } else {
                    perror("Error reading input");
                    exit(EXIT_FAILURE);
                }
            }
        };
        buffer[(strlen(buffer)-1)]='\0';  //Remove NewLine

        Command commands[MAX_COMMANDS];
        int cmdNum = parseCommands(buffer, commands);

        if (cmdNum <= 0) {
            continue;
        } else if (cmdNum == 1 && isInternalCommand(commands[0])) {
            executeInternalCommand(commands[0]);
        } else {
            executePipeline(commands, cmdNum);
        }

     }
    return 0;
}

// Makes it so the shell won't terminate when SIGINT is received
void sigint_handler(int sig) {
    (void)sig;
    write(STDOUT_FILENO, "\n", 1);
}

// Parse command line arguments and identify IO redirection
int parseCommands(char *buffer, Command commands[]) {
    char *token = strtok(buffer," \n");

    int cmdIndex = 0;
    int argIndex = 0;
    commands[cmdIndex].inputFile = NULL;
    commands[cmdIndex].outputFile = NULL;

       // Tokenization of the input command into arguments
    while (token != NULL) {
        if (strcmp(token, "|") == 0) {
            commands[cmdIndex].args[argIndex] = NULL;
            cmdIndex++;
            argIndex = 0;
            commands[cmdIndex].inputFile = NULL;
            commands[cmdIndex].outputFile = NULL;
        } else if (strcmp(token, "<") == 0) {
            commands[cmdIndex].inputFile = strtok(NULL, " ");
        } else if (strcmp(token, ">") == 0) {
            commands[cmdIndex].outputFile = strtok(NULL, " ");
        } else {
            commands[cmdIndex].args[argIndex] = token;
            argIndex++;
        }
        token = strtok(NULL, " ");
    }
    commands[cmdIndex].args[argIndex] = NULL;

    return (cmdIndex + 1);
}

int redirectOutput(char *outputFile) {
    int fd = open(outputFile, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (fd < 0) {
        perror("Failed to open output file");
        return(-1);
    }
    if (dup2(fd, STDOUT_FILENO) < 0) {
        perror("Failed to redirect output");
        close(fd);
        return(-1);
    }
    close(fd);
    return 0;
}

int redirectInput(char *inputFile) {
    int fd = open(inputFile, O_RDONLY);
    if (fd < 0) {
        perror("Failed to open input file");
        return -1;
    }
    if (dup2(fd, STDIN_FILENO) < 0) {
        perror("Failed to redirect stdin");
        close(fd);
        return -1;
    }
    close(fd);
    return 0;
}

int isInternalCommand(Command command) {
    if (strcmp(command.args[0], "cd") == 0 || strcmp(command.args[0], "exit") == 0) {
        return 1;
    } else {
        return 0;
    }
}

int executeInternalCommand(Command command) {
    if (command.args[0] == NULL) {
        return -1; // No command entered
    }
    if(strcmp(command.args[0],"exit")==0){
        _exit(EXIT_SUCCESS);
    }
    if(strcmp(command.args[0],"cd")==0){
        char *directory;

        //I wanted it to return home like linux normally does when you type cd with no arguments or cd ~
        if(command.args[1]==NULL || strcmp(command.args[1],"~")==0){
            directory = getenv("HOME");
        } else {
            directory = command.args[1];
        }
        if (directory == NULL) {
            fprintf(stderr, "cd: HOME not set\n");
            return -1;
        }
        if(chdir(directory)!=0){
            perror("cd failed");
            return -1;
        }
        return 0;
    }
}

// Piping and command execution function
int executePipeline(Command commands[], int cmdNum) {

    if (cmdNum < 1 || cmdNum > MAX_COMMANDS) {
        printf(errno, "Incorrect number of commands");
        return -1;
    }

    int status;
    int pipeCount = cmdNum - 1;
    int pipes[MAX_COMMANDS - 1][2];
    pid_t children[cmdNum];

    // Open pipe file descriptors
    for (int i = 0; i < pipeCount; i++) {
        if (pipe(pipes[i]) < 0) {
            perror("Pipe creation failed");
            for (int j = 0; j < i; j++) {
                close(pipes[j][0]);
                close(pipes[j][1]);
            }
            perror("Piping failed");
            return -1;
        }
    }

    // Create a child process for each command, cofigure I/O, and execute
    for (int i = 0; i < cmdNum; i++) {
        children[i] = fork();

        // Current child process
        if (children[i] == 0) {
            signal(SIGINT, SIG_DFL);

            if (i > 0) {
                if (dup2(pipes[i - 1][0], STDIN_FILENO) < 0) {
                    perror("pipe redirection failed");
                    _exit(EXIT_FAILURE);
                }
            }
            if (i < cmdNum - 1) {
                if (dup2(pipes[i][1], STDOUT_FILENO) < 0) {
                    perror("pipe redirection failed");
                    _exit(EXIT_FAILURE);
                }
            }

            // Close open file descriptors in child
            for (int j = 0; j < pipeCount; j++) {
                close(pipes[j][0]);
                close(pipes[j][1]);
            }

            // Redirecting I/O
            if (commands[i].inputFile != NULL) {
                if(redirectInput(commands[i].inputFile) < 0) {
                    _exit(EXIT_FAILURE);
                }
            }
            if (commands[i].outputFile != NULL) {
                if(redirectOutput(commands[i].outputFile) < 0) {
                    _exit(EXIT_FAILURE);
                }
            }

            // Check for and run internal commands in child
            if(isInternalCommand(commands[i])) {
                if (executeInternalCommand(commands[i]) < 0) {
                    _exit(EXIT_FAILURE);
                }
            } else { // Otherwise run external command in child
                execvp(commands[i].args[0], commands[i].args);
                perror("Program execution failed"); //Execvp returns on failure
                _exit(EXIT_FAILURE);
            }

        } else if (children[i] < 0) { 
            // Fork Failure
            perror("Fork failed");

            // Close open file descriptors on fork failure
            for (int j = 0; j < pipeCount; j++) {
                close(pipes[j][0]);
                close(pipes[j][1]);
            }
            // Wait for successfully forked children on fork failure
            for (int c = 0; c < i; c++) {
                while(waitpid(children[c], &status, 0) == -1) {
                    if (errno == EINTR) {
                        continue;
                    }
                    perror("waitpid failed");
                    break;
                }
            }
            return -1;
        }
    }

    // Close file descriptors in parent
    for (int j = 0; j < pipeCount; j++) {
       close(pipes[j][0]);
       close(pipes[j][1]);
    }

    // Waiting for children
    for (int c = 0; c < cmdNum; c++) {
        while(waitpid(children[c], &status, 0) == -1) {
            if (errno == EINTR) {
                continue;
            }
            perror("waitpid failed");
            break;
        }
    }
    return 0;
}

void debugPrint(char **args, char *inputFile, char *outputFile) {
    printf("Arguments:\n");
    for (int i = 0; args[i] != NULL; i++) {
        printf("args[%d]: %s\n", i, args[i]);
    }
    if (inputFile != NULL) {
        printf("Input File: %s\n", inputFile);
    }
    if (outputFile != NULL) {
        printf("Output File: %s\n", outputFile);
    }
}

void testPrint(Command commands[], int cmdNum) {
    int cmdIndex = 0;
    printf("Num commands: %d\n", cmdNum);

    while (cmdIndex < cmdNum) {
        for (int i = 0; commands[cmdIndex].args[i] != NULL; i++) {
            printf("Command[%d] args[%d]: %s\n", cmdIndex, i, commands[cmdIndex].args[i]);
        }
        if (commands[cmdIndex].inputFile != NULL) {
            printf("Input File: %s\n", commands[cmdIndex].inputFile);
        }
        if (commands[cmdIndex].outputFile != NULL) {
            printf("Output File: %s\n", commands[cmdIndex].outputFile);
        }
        cmdIndex++;
    }
}