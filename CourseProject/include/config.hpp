#pragma once
#include <map>
#include <string>
#include <vector>

using namespace std;

struct Job {
    string id;
    vector<string> command;
    vector<string> depends_on;
    string semaphore;
};

struct Config {
    int max_parallel = 1;
    map<string, int> semaphores;
    vector<Job> jobs;
};

bool parse_config(const string &text, Config &config, string &error);