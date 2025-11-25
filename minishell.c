/*******************************************************************************
 * Name        : minishell.c
 * Author      : Jacob Choi
 * Class       : Systems Programming: CS-392
 * Date        : 4/7/2025
 ******************************************************************************/
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <dirent.h>
#include <sys/stat.h>
#include <unistd.h>
#include <sys/types.h>
#include <pwd.h>
#include <errno.h>
#include <sys/wait.h>
#include <signal.h>

#define BLUE "\x1b[34;1m"
#define DEFAULT "\x1b[0m"

char *input;
char *cwd;
size_t bufsize;
volatile sig_atomic_t interrupted;

// struct for processes, stores pid, user, and command
typedef struct
{
    pid_t pid;
    char *user;
    char *command;
} process;

void exit_fun() // frees allocated memory and exits shell
{ 
    free(input);
    free(cwd);
    exit(EXIT_SUCCESS);
}

void signals(int signum) // signal handler for SIGINT: sets interrupted flag
{ 
    interrupted = 1;
}

int compare_processes(const void *a, const void *b) // qsort comparator for sorting processes by pid
{
    process *x = (process *)a;
    process *y = (process *)b;
    return (x->pid - y->pid);
}

void pwd() // prints absolute working directory
{ 
    if (getcwd(cwd, FILENAME_MAX) == NULL)
    {
        printf("Error: Cannot get current working directory. %s.\n", strerror(errno));
        exit(EXIT_FAILURE);
    }
    printf("%s\n", cwd);
}

void cd(char *path) // change directory to specified path, including starting from current dir, ~, and /. changes to ~ if no args given
{ 
    char *temp;
    if (path == NULL || strcmp(path, "~") == 0)
    {
        uid_t id = getuid();
        struct passwd *pswd = getpwuid(id);
        if (chdir(pswd->pw_dir) != 0)
        {
            printf("Error: Cannot get passwd entry. %s.\n", strerror(errno));
        }
    }
    else
    {
        temp = strtok(path, " ");
        if (strtok(NULL, " ") != NULL)
        {
            printf("Error: Too many arguments to cd.\n");
        }
        else
        {
            if (path[0] == '~')
            {
                uid_t id = getuid();
                struct passwd *pswd = getpwuid(id);
                if (chdir(pswd->pw_dir) != 0)
                {
                    printf("Error: Cannot get passwd entry. %s.\n", strerror(errno));
                }
                if (chdir(path + 2) != 0)
                {
                    printf("Error: Cannot change directory to %s/%s. %s.\n", pswd->pw_dir, path + 2, strerror(errno));
                }
            }
            else
            {
                if (chdir(path) != 0)
                {
                    printf("Error: Cannot change directory to %s. %s.\n", path, strerror(errno));
                }
            }
        }
    }
}

void lf() // lists non-hidden entries in current working directory
{ 
    DIR *dp = opendir(cwd);
    struct dirent *dirp;
    struct stat fileinfo;

    while ((dirp = readdir(dp)) != NULL)
    {
        stat(dirp->d_name, &fileinfo);
        if (strcmp(dirp->d_name, ".") != 0 && strcmp(dirp->d_name, "..") != 0)
        {
            printf("%s\n", dirp->d_name);
        }
    }
    closedir(dp);
}

int process_processes(char *path, process *proc_array, int i) // extracts pid, user, and cmdline from /proc/[pid]; stores in proc_array and returns new index
{ 
    DIR *dp = opendir(path);
    struct dirent *dirp;
    char copypath[FILENAME_MAX];
    char fullpath[FILENAME_MAX];
    strcpy(copypath, path);
    char *temp = strtok(copypath, "/");
    temp = strtok(NULL, "/");
    proc_array[i].pid = atoi(temp);
    struct stat fileinfo;
    FILE *file;
    while ((dirp = readdir(dp)) != NULL)
    {
        if (strcmp(dirp->d_name, ".") == 0 || strcmp(dirp->d_name, "..") == 0)
            continue;
        snprintf(fullpath, sizeof(fullpath), "%s/%s", path, dirp->d_name);
        if (stat(fullpath, &fileinfo) != 0)
        {
            continue;
        }
        if (S_ISREG(fileinfo.st_mode) != 0)
        {
            if (strcmp(dirp->d_name, "cmdline") == 0)
            {
                file = fopen(fullpath, "r");
                if (file == NULL)
                {
                    printf("Error: open() failed. %s.\n", strerror(errno));
                    continue;
                }
                proc_array[i].command = malloc(512);
                memset(proc_array[i].command, 0, 512);
                if (proc_array[i].command == NULL)
                {
                    printf("Error: malloc() failed. %s.\n", strerror(errno));
                    continue;
                }
                if (fgets(proc_array[i].command, 512, file) == NULL)
                {
                    free(proc_array[i].command);
                    continue;
                }
                uid_t uid = fileinfo.st_uid;
                struct passwd *user = getpwuid(uid);
                if (user == NULL)
                {
                    printf("Error: Cannot get passwd entry. %s.\n", strerror(errno));
                    fclose(file);
                    continue;
                }
                proc_array[i].user = malloc(1024);
                if (proc_array[i].user == NULL)
                {
                    printf("Error: malloc() failed. %s.\n", strerror(errno));
                    continue;
                }
                strcpy(proc_array[i].user, user->pw_name);
                i = i + 1;
                fclose(file);
            }
        }
    }
    closedir(dp);
    return i;
}

void lp() // lists running processes by scanning /proc and sorting by pid
{ 
    DIR *dp = opendir("/proc/");
    DIR *inner_dp;
    struct dirent *dirp;
    char path[FILENAME_MAX];
    process proc_array[1024];
    if (dp == NULL)
    {
        printf("Error: Cannot open /proc. %s.\n", strerror(errno));
    }
    struct stat fileinfo;
    int i = 0;
    while ((dirp = readdir(dp)) != NULL)
    {
        if (strcmp(dirp->d_name, ".") == 0 || strcmp(dirp->d_name, "..") == 0)
            continue; // skips hidden processes
        snprintf(path, sizeof(path), "/proc/%s", dirp->d_name);
        stat(path, &fileinfo);
        if (S_ISDIR(fileinfo.st_mode) != 0)
        {
            inner_dp = opendir(path);
            if (inner_dp)
            {
                closedir(inner_dp);
                i = process_processes(path, proc_array, i);
            }
        }
        else
        {
            continue;
        }
    }
    closedir(dp);
    qsort(proc_array, i, sizeof(process), compare_processes);
    for (int j = 0; j < i; j++)
    {
        printf("%d %s %s\n", proc_array[j].pid, proc_array[j].user, proc_array[j].command);
        free(proc_array[j].user);
        free(proc_array[j].command);
    }
}

void exec(char *process) // if command is not in manually coded processes, attempts to create subprocess and execute command
{
    pid_t p;
    int stat;
    if ((p = fork()) < 0)
    {
        printf("Error: fork() failed. %s.\n", strerror(errno));
    }
    else if (p == 0) // only in child process
    { 
        char *temp;
        char *tokens[50]; // allows up to 50 args
        int i = 0;
        temp = strtok(process, " ");
        while (temp != NULL && i < 50)
        {
            tokens[i] = temp;
            i++;
            temp = strtok(NULL, " ");
        }
        tokens[i] = NULL;
        execvp(tokens[0], tokens);                              // execs with given args, process is taken over by exec
        printf("Error: exec() failed. %s.\n", strerror(errno)); // only prints on failure
        exit(EXIT_FAILURE);
    }
    else
    {
        if (wait(&stat) == -1) // parent process waits, and errors on failure
        { 
            printf("Error: wait() failed. %s.\n", strerror(errno));
        }
    }
}

void loop() // continually brings up terminal prompt until exited with "exit"
{ 
    while (1)
    {
        if (getcwd(cwd, FILENAME_MAX) == NULL)
        {
            printf("Error: Cannot get current working directory. %s.\n", strerror(errno));
            exit_fun();
        }
        printf("%s[%s]%s> ", BLUE, cwd, DEFAULT);
        if (getline(&input, &bufsize, stdin) == -1)
        {
            if (interrupted == 1)
            {
                clearerr(stdin);
                interrupted = 0;
                printf("\n");
                continue;
            }
            else
            {
                printf("Error: Failed to read from stdin. %s.\n", strerror(errno));
                exit_fun();
            }
        }
        input[strcspn(input, "\n")] = '\0';
        if (strcmp(input, "cd") == 0)
        { // no args given to cd
            cd("~");
        }
        else if (input[0] == 'c' && input[1] == 'd')
        {
            cd(input + 3);
        }
        else if (strcmp(input, "pwd") == 0)
        {
            pwd();
        }
        else if (strcmp(input, "lf") == 0)
        {
            lf();
        }
        else if (strcmp(input, "lp") == 0)
        {
            lp();
        }
        else if (strcmp(input, "exit") == 0)
        {
            exit_fun();
        }
        else
        {
            exec(input);
        }
        interrupted = 0;
    }
}

int main(int argc, char *argv[])
{
    bufsize = 4096;
    input = (char *)malloc(bufsize);
    cwd = (char *)malloc(FILENAME_MAX);
    if (input == NULL || cwd == NULL)
    {
        printf("Error: malloc() failed. %s.\n", strerror(errno));
    }
    // handles signals so CTRL+C interupts subprocess rather than minishell
    struct sigaction action = {0};
    action.sa_handler = signals;
    action.sa_flags = 0;
    sigaction(SIGINT, &action, NULL);

    loop();
    exit(0);
}