#include "config.hpp"
#include <climits>
#include <queue>
#include <set>

using namespace std;

string trim(const string &s) {
    size_t first = s.find_first_not_of(" \t\r");
    if (first == string::npos) return "";

    size_t last = s.find_last_not_of(" \t\r");
    return s.substr(first, last - first + 1);
}

bool field(const string &s, string &key, string &value) {
    size_t p = s.find(':');
    if (p == string::npos) return false;

    key = trim(s.substr(0, p));
    value = trim(s.substr(p + 1));

    return !key.empty();
}

bool positive_number(const string &s, int &number) {
    if (s.empty()) return false;

    number = 0;

    for (char c : s) {
        if (c < '0' || c > '9') return false;

        int digit = c - '0';

        if (number > (INT_MAX - digit) / 10) return false;

        number = number * 10 + digit;
    }

    return number > 0;
}

bool string_list(const string &s, vector<string> &result) {
    string text = trim(s);

    if (text.size() < 2 || text.front() != '[' || text.back() != ']')
        return false;

    text = text.substr(1, text.size() - 2);
    result.clear();

    if (trim(text).empty()) return true;

    string item;
    char quote = 0;

    for (size_t i = 0; i <= text.size(); i++) {
        char c = i == text.size() ? ',' : text[i];

        if (quote != 0) {
            if (c == quote) {
                quote = 0;
            } else {
                item += c;
            }
        } else if (c == '"' || c == '\'') {
            quote = c;
        } else if (c == ',') {
            item = trim(item);

            if (item.empty()) return false;

            result.push_back(item);
            item.clear();
        } else {
            item += c;
        }
    }

    return quote == 0;
}

bool check_graph(const Config &config, string &error) {
    int n = (int)config.jobs.size();

    if (n == 0) {
        error = "no jobs";
        return false;
    }

    map<string, int> ids;

    for (int i = 0; i < n; i++) {
        const Job &job = config.jobs[i];

        if (job.id.empty() || job.id.find_first_of(" \t\r") != string::npos || ids.count(job.id)) {
            error = "duplicate or invalid job ID";
            return false;
        }

        ids[job.id] = i;

        if (job.command.empty() || job.command[0].empty()) {
            error = "empty command in " + job.id;
            return false;
        }

        if (!job.semaphore.empty() &&
            !config.semaphores.count(job.semaphore)) {
            error = "unknown semaphore: " + job.semaphore;
            return false;
        }
    }

    vector<vector<int>> next(n), neighbours(n);
    vector<int> degree(n, 0);

    for (int i = 0; i < n; i++) {
        set<string> used;

        for (const string &dep : config.jobs[i].depends_on) {
            if (!ids.count(dep) || used.count(dep)) {
                error = "unknown or duplicate dependency: " + dep;
                return false;
            }

            used.insert(dep);

            int parent = ids[dep];

            next[parent].push_back(i);
            neighbours[parent].push_back(i);
            neighbours[i].push_back(parent);
            degree[i]++;
        }
    }

    queue<int> q;
    int starts = 0;
    int finishes = 0;

    for (int i = 0; i < n; i++) {
        if (degree[i] == 0) {
            q.push(i);
            starts++;
        }

        if (next[i].empty()) finishes++;
    }

    if (starts == 0 || finishes == 0) {
        error = "missing starting or finishing jobs";
        return false;
    }

    int count = 0;

    while (!q.empty()) {
        int v = q.front();
        q.pop();
        count++;

        for (int child : next[v]) {
            if (--degree[child] == 0) {
                q.push(child);
            }
        }
    }

    if (count != n) {
        error = "cycle detected";
        return false;
    }

    vector<bool> seen(n, false);

    q.push(0);
    seen[0] = true;
    count = 0;

    while (!q.empty()) {
        int v = q.front();
        q.pop();
        count++;

        for (int u : neighbours[v]) {
            if (!seen[u]) {
                seen[u] = true;
                q.push(u);
            }
        }
    }

    if (count != n) {
        error = "disconnected DAG";
        return false;
    }

    return true;
}

bool parse_config(const string &text, Config &config, string &error) {
    config = Config();
    error.clear();

    string section;

    bool has_parallel = false;
    bool has_jobs = false;
    bool has_semaphores = false;

    set<string> job_fields;

    size_t pos = 0;
    int line_number = 0;

    while (pos < text.size()) {
        size_t end = text.find('\n', pos);
        string raw = text.substr(pos, end - pos);

        pos = end == string::npos ? text.size() : end + 1;
        line_number++;

        string line = trim(raw);
        if (line.empty()) continue;

        if (raw.find('\t') != string::npos) {
            error = "tabs are not supported";
            return false;
        }

        int indent = 0;

        while (indent < (int)raw.size() && raw[indent] == ' ') {
            indent++;
        }

        string key, value;

        if (indent == 0) {
            if (!field(line, key, value)) {
                error = "invalid YAML";
                return false;
            }

            if (key == "max_parallel" && !has_parallel) {
                if (!positive_number(value, config.max_parallel)) {
                    error = "max_parallel must be positive";
                    return false;
                }

                has_parallel = true;
                section.clear();
            } else if (key == "semaphores" && !has_semaphores && value.empty()) {
                has_semaphores = true;
                section = "semaphores";
            } else if (key == "jobs" && !has_jobs && value.empty()) {
                has_jobs = true;
                section = "jobs";
            } else {
                error = "unexpected YAML section";
                return false;
            }
        } else if (indent == 2 && section == "semaphores") {
            if (!field(line, key, value) ||
                config.semaphores.count(key)) {
                error = "invalid or duplicate semaphore";
                return false;
            }

            int count;

            if (!positive_number(value, count)) {
                error = "invalid semaphore degree";
                return false;
            }

            config.semaphores[key] = count;
        } else if (indent == 2 && section == "jobs") {
            if (!field(line, key, value) ||
                key != "- id" || value.empty()) {
                error = "expected - id: name";
                return false;
            }

            Job job;
            job.id = value;

            config.jobs.push_back(job);
            job_fields.clear();
        } else if (indent == 4 && section == "jobs" && !config.jobs.empty()) {
            if (!field(line, key, value) ||
                job_fields.count(key)) {
                error = "invalid or duplicate job field";
                return false;
            }

            job_fields.insert(key);
            Job &job = config.jobs.back();

            if (key == "command") {
                if (!string_list(value, job.command)) {
                    error = "invalid command list";
                    return false;
                }
            } else if (key == "depends_on") {
                if (!string_list(value, job.depends_on)) {
                    error = "invalid depends_on list";
                    return false;
                }
            } else if (key == "semaphore") {
                if (value.empty()) {
                    error = "empty semaphore";
                    return false;
                }

                job.semaphore = value;
            } else {
                error = "unknown job field";
                return false;
            }
        } else {
            error = "invalid indentation at line " + to_string(line_number);
            return false;
        }
    }

    if (!has_parallel || !has_jobs) {
        error = "missing max_parallel or jobs";
        return false;
    }

    return check_graph(config, error);
}