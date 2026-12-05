#include "scheduler.hpp"
#include <cerrno>
#include <csignal>
#include <fcntl.h>
#include <semaphore.h>
#include <sys/wait.h>
#include <unistd.h>

using namespace std;

volatile sig_atomic_t stop_requested = 0;

void on_signal(int) {
    stop_requested = 1;
}

struct Semaphore {
    string name;
    string system_name;
    sem_t *handle;
};

struct Running {
    pid_t pid;
    int index;
};

int run_jobs(const Config &config) {
    struct sigaction action = {};
    action.sa_handler = on_signal;
    sigemptyset(&action.sa_mask);

    if (sigaction(SIGINT, &action, nullptr) < 0 || sigaction(SIGTERM, &action, nullptr) < 0) {
        return 2;
    }

    vector<Semaphore> semaphores;
    int result = 0;
    int number = 0;

    for (const auto &entry : config.semaphores) {
        Semaphore s;

        s.name = entry.first;
        s.system_name = "/dag32_" + to_string(getpid()) + "_" + to_string(number++);

        s.handle = sem_open(s.system_name.c_str(), O_CREAT | O_EXCL, 0600, entry.second);

        if (s.handle == SEM_FAILED) {
            result = 2;
            break;
        }

        semaphores.push_back(s);
    }

    int n = (int)config.jobs.size();
    map<string, int> ids;

    for (int i = 0; i < n; i++) {
        ids[config.jobs[i].id] = i;
    }

    vector<vector<int>> children(n);
    vector<int> remaining(n, 0);
    vector<int> state(n, 0);

    for (int i = 0; i < n; i++) {
        remaining[i] = (int)config.jobs[i].depends_on.size();

        for (const string &dep : config.jobs[i].depends_on) {
            children[ids[dep]].push_back(i);
        }
    }

    vector<Running> running;
    int completed = 0;

    while (result == 0 && completed < n) {
        if (stop_requested) {
            result = 1;
            break;
        }

        for (int i = 0; i < n && (int)running.size() < config.max_parallel; i++) {
            if (stop_requested) {
                result = 1;
                break;
            }

            if (state[i] != 0 || remaining[i] != 0) {
                continue;
            }

            sem_t *sem = nullptr;

            if (!config.jobs[i].semaphore.empty()) {
                for (Semaphore &s : semaphores) {
                    if (s.name == config.jobs[i].semaphore) {
                        sem = s.handle;
                    }
                }

                if (sem_trywait(sem) < 0) {
                    if (errno == EAGAIN || errno == EINTR) {
                        continue;
                    }

                    result = 2;
                    break;
                }
            }

            vector<char *> args;

            for (const string &word : config.jobs[i].command) {
                args.push_back(const_cast<char *>(word.c_str()));
            }

            args.push_back(nullptr);

            pid_t pid = fork();

            if (pid < 0) {
                if (sem != nullptr) {
                    sem_post(sem);
                }

                result = 2;
                break;
            }

            if (pid == 0) {
                if (setpgid(0, 0) < 0) {
                    _exit(127);
                }

                struct sigaction defaults = {};
                defaults.sa_handler = SIG_DFL;
                sigemptyset(&defaults.sa_mask);

                sigaction(SIGINT, &defaults, nullptr);
                sigaction(SIGTERM, &defaults, nullptr);

                execvp(args[0], args.data());
                _exit(127);
            }

            setpgid(pid, pid);

            running.push_back({pid, i});
            state[i] = 1;

            string message = "START " + config.jobs[i].id + "\n";
            write(STDOUT_FILENO, message.c_str(), message.size());
        }

        if (result != 0) break;

        if (running.empty()) {
            result = 2;
            break;
        }

        int status = 0;
        pid_t finished;

        do {
            finished = waitpid(-1, &status, 0);
        } while (finished < 0 && errno == EINTR && !stop_requested);

        if (stop_requested) {
            result = 1;
            break;
        }

        if (finished < 0) {
            result = 2;
            break;
        }

        int pos = -1;

        for (int i = 0; i < (int)running.size(); i++) {
            if (running[i].pid == finished) {
                pos = i;
                break;
            }
        }

        if (pos == -1) continue;

        int index = running[pos].index;
        running.erase(running.begin() + pos);

        const Job &job = config.jobs[index];

        if (!job.semaphore.empty()) {
            for (Semaphore &s : semaphores) {
                if (s.name == job.semaphore && sem_post(s.handle) < 0) {
                    result = 2;
                }
            }
        }

        if (result != 0) break;

        if (!WIFEXITED(status) || WEXITSTATUS(status) != 0) {
            string message = "FAIL " + job.id + "\n";
            write(STDERR_FILENO, message.c_str(), message.size());

            result = 1;
            break;
        }

        string message = "DONE " + job.id + "\n";
        write(STDOUT_FILENO, message.c_str(), message.size());

        state[index] = 2;
        completed++;

        for (int child : children[index]) {
            remaining[child]--;
        }
    }

    if (result != 0) {
        for (const Running &job : running) {
            kill(-job.pid, SIGKILL);
        }

        for (const Running &job : running) {
            int status;

            while (waitpid(job.pid, &status, 0) < 0 && errno == EINTR) {}
        }

        string message = "DAG ABORTED\n";
        write(STDERR_FILENO, message.c_str(), message.size());
    } else {
        string message = "DAG SUCCESS\n";
        write(STDOUT_FILENO, message.c_str(), message.size());
    }

    for (Semaphore &s : semaphores) {
        sem_close(s.handle);
        sem_unlink(s.system_name.c_str());
    }

    return result;
}