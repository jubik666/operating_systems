#include "config.hpp"
#include "scheduler.hpp"
#include <cerrno>
#include <fcntl.h>
#include <unistd.h>

using namespace std;

int main(int argc, char *argv[]) {
    if (argc != 2) {
        const string message = "Usage: ./dag_scheduler config.yaml\n";
        write(STDERR_FILENO, message.c_str(), message.size());
        return 2;
    }

    int fd = open(argv[1], O_RDONLY);
    if (fd < 0) {
        const string message = "Cannot open YAML file\n";
        write(STDERR_FILENO, message.c_str(), message.size());
        return 2;
    }

    string text;
    char buffer[4096];

    while (true) {
        ssize_t n = read(fd, buffer, sizeof(buffer));

        if (n == 0) break;

        if (n < 0) {
            if (errno == EINTR) continue;

            const string message = "Cannot read YAML file\n";
            write(STDERR_FILENO, message.c_str(), message.size());
            close(fd);
            return 2;
        }

        text.append(buffer, n);
    }

    if (close(fd) < 0) return 2;

    Config config;
    string error;

    if (!parse_config(text, config, error)) {
        string message = "Invalid DAG: " + error + "\n";
        write(STDERR_FILENO, message.c_str(), message.size());
        return 2;
    }

    return run_jobs(config);
}