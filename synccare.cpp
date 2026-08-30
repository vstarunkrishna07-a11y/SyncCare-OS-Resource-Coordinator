#include <iostream>
#include <vector>
#include <string>
#include <iomanip>
#include <pthread.h>
#include <unistd.h>

using namespace std;

// ANSI Terminal Colors for Real-Time Logging
#define RESET   "\033[0m"
#define RED     "\033[31m"
#define GREEN   "\033[32m"
#define YELLOW  "\033[33m"
#define BLUE    "\033[34m"
#define CYAN    "\033[36m"
#define BOLD    "\033[1m"

// Global System Parameters
int num_patients;
int num_resources;

vector<string> resource_names;
vector<int> available;
vector<vector<int>> maximum;
vector<vector<int>> allocation;
vector<vector<int>> need;

// POSIX Synchronization Primitives
pthread_mutex_t resource_mutex;
pthread_cond_t can_allocate_cond;

// Function to print resource matrices in formatted tables
void printSystemState() {
    cout << "\n" << CYAN << "---------------- CURRENT SYSTEM MATRIX STATE ----------------" << RESET << "\n";
    cout << left << setw(12) << "Patient" 
         << setw(20) << "Allocation" 
         << setw(20) << "Max Claim" 
         << setw(20) << "Remaining Need" << "\n";
    
    for (int i = 0; i < num_patients; i++) {
        string alloc_str = "[ ";
        string max_str = "[ ";
        string need_str = "[ ";
        for (int j = 0; j < num_resources; j++) {
            alloc_str += to_string(allocation[i][j]) + " ";
            max_str += to_string(maximum[i][j]) + " ";
            need_str += to_string(need[i][j]) + " ";
        }
        alloc_str += "]";
        max_str += "]";
        need_str += "]";

        cout << left << setw(12) << ("P" + to_string(i))
             << setw(20) << alloc_str
             << setw(20) << max_str
             << setw(20) << need_str << "\n";
    }

    cout << "\n" << BOLD << "Available Resources: " << RESET << "[ ";
    for (int j = 0; j < num_resources; j++) {
        cout << resource_names[j] << ": " << available[j] << (j == num_resources - 1 ? "" : " | ");
    }
    cout << " ]\n";
    cout << CYAN << "-------------------------------------------------------------" << RESET << "\n\n";
}

// Banker's Algorithm: Safety State Check
bool isSafeState(vector<int>& safe_sequence) {
    vector<int> work = available;
    vector<bool> finish(num_patients, false);
    safe_sequence.clear();

    // Mark already completed patients as finished
    for (int p = 0; p < num_patients; p++) {
        bool all_zero_need = true;
        for (int j = 0; j < num_resources; j++) {
            if (need[p][j] != 0 || allocation[p][j] != 0) {
                all_zero_need = false;
                break;
            }
        }
        if (all_zero_need) {
            finish[p] = true;
        }
    }

    int completed_in_pass = 0;
    int remaining_active = 0;
    for (int p = 0; p < num_patients; p++) {
        if (!finish[p]) remaining_active++;
    }

    while (completed_in_pass < remaining_active) {
        bool found = false;
        for (int p = 0; p < num_patients; p++) {
            if (!finish[p]) {
                bool possible = true;
                for (int j = 0; j < num_resources; j++) {
                    if (need[p][j] > work[j]) {
                        possible = false;
                        break;
                    }
                }

                if (possible) {
                    for (int j = 0; j < num_resources; j++) {
                        work[j] += allocation[p][j];
                    }
                    finish[p] = true;
                    safe_sequence.push_back(p);
                    found = true;
                    completed_in_pass++;
                }
            }
        }

        if (!found) {
            return false;
        }
    }
    return true;
}

// Banker's Resource Allocation Request Handler
bool requestResources(int patient_id, const vector<int>& request) {
    // 1. Verify request is within declared need
    for (int j = 0; j < num_resources; j++) {
        if (request[j] > need[patient_id][j]) {
            return false;
        }
    }

    // 2. Verify request is within currently available units
    for (int j = 0; j < num_resources; j++) {
        if (request[j] > available[j]) {
            return false;
        }
    }

    // 3. Speculative Allocation (Trial run)
    for (int j = 0; j < num_resources; j++) {
        available[j] -= request[j];
        allocation[patient_id][j] += request[j];
        need[patient_id][j] -= request[j];
    }

    vector<int> safe_seq;
    bool safe = isSafeState(safe_seq);

    if (safe) {
        cout << GREEN << "[BANKER'S CHECK PASSED] Safe Sequence Found: ";
        for (size_t i = 0; i < safe_seq.size(); i++) {
            cout << "P" << safe_seq[i] << (i == safe_seq.size() - 1 ? "" : " -> ");
        }
        cout << RESET << "\n";
        return true;
    } else {
        // Rollback speculative allocation if state is unsafe
        for (int j = 0; j < num_resources; j++) {
            available[j] += request[j];
            allocation[patient_id][j] -= request[j];
            need[patient_id][j] += request[j];
        }
        return false;
    }
}

// Release resources upon treatment completion
void releaseResources(int patient_id) {
    cout << YELLOW << "\n[TREATMENT COMPLETED] Patient P" << patient_id << " discharged. Releasing resources: [ ";
    for (int j = 0; j < num_resources; j++) {
        available[j] += allocation[patient_id][j];
        cout << resource_names[j] << ": " << allocation[patient_id][j] << " ";
        allocation[patient_id][j] = 0;
        need[patient_id][j] = 0;
    }
    cout << "]" << RESET << "\n";
    printSystemState();
}

// Patient Thread Routine
void* patientThreadRoutine(void* arg) {
    int id = *((int*)arg);
    delete (int*)arg;

    vector<int> request = need[id];

    // Entering Critical Section
    pthread_mutex_lock(&resource_mutex);

    cout << BLUE << "[PATIENT ARRIVAL] Patient P" << id << " requesting units: [ ";
    for (int j = 0; j < num_resources; j++) {
        cout << resource_names[j] << ": " << request[j] << (j == num_resources - 1 ? "" : ", ");
    }
    cout << " ]" << RESET << "\n";

    // Wait if granting allocation leads to an unsafe state
    while (!requestResources(id, request)) {
        cout << RED << "[DEADLOCK PREVENTED] Patient P" << id << " allocation denied (Unsafe State). Thread sleeping..." << RESET << "\n";
        pthread_cond_wait(&can_allocate_cond, &resource_mutex);
        cout << YELLOW << "[THREAD AWOKEN] Patient P" << id << " re-evaluating request against updated pool..." << RESET << "\n";
    }

    cout << GREEN << "[RESOURCE ALLOCATED] Patient P" << id << " admitted to ICU." << RESET << "\n";
    printSystemState();

    pthread_mutex_unlock(&resource_mutex);

    // Simulate treatment time
    sleep(3);

    // Re-acquire lock to release resources safely
    pthread_mutex_lock(&resource_mutex);
    releaseResources(id);
    pthread_cond_broadcast(&can_allocate_cond); // Signal all waiting threads
    pthread_mutex_unlock(&resource_mutex);

    pthread_exit(nullptr);
}

int main() {
    cout << BOLD << CYAN;
    cout << "======================================================================\n";
    cout << "      SyncCare: Real-Time Critical Care Resource Coordinator          \n";
    cout << "      Module 1 (Multithreading) & Module 2 (Deadlock Avoidance)       \n";
    cout << "======================================================================\n" << RESET;

    // Interactive Input: Resources
    cout << "Enter number of Critical Resource Types (e.g., 3): ";
    cin >> num_resources;

    resource_names.resize(num_resources);
    available.resize(num_resources);

    for (int i = 0; i < num_resources; i++) {
        cout << "  Resource " << i + 1 << " Name (e.g., ICUBeds, Ventilators, Oxygen): ";
        cin >> resource_names[i];
        cout << "  Total Available Instances of " << resource_names[i] << ": ";
        cin >> available[i];
    }

    // Interactive Input: Patients (Threads)
    cout << "\nEnter number of Patients (Threads) (e.g., 5): ";
    cin >> num_patients;

    maximum.resize(num_patients, vector<int>(num_resources));
    allocation.resize(num_patients, vector<int>(num_resources, 0));
    need.resize(num_patients, vector<int>(num_resources));

    cout << "\nEnter Maximum Resource Claim for each Patient:\n";
    for (int i = 0; i < num_patients; i++) {
        cout << "  Patient P" << i << " Max Demands:\n";
        for (int j = 0; j < num_resources; j++) {
            cout << "    " << resource_names[j] << ": ";
            cin >> maximum[i][j];
            need[i][j] = maximum[i][j]; // Initial need equals maximum demand
        }
    }

    printSystemState();

    // Initialize POSIX Synchronization
    pthread_mutex_init(&resource_mutex, nullptr);
    pthread_cond_init(&can_allocate_cond, nullptr);

    vector<pthread_t> threads(num_patients);

    cout << BOLD << "\n>>> Spawning Patient Worker Threads (Simulating ICU Admission) <<<\n\n" << RESET;

    for (int i = 0; i < num_patients; i++) {
        int* id = new int(i);
        pthread_create(&threads[i], nullptr, patientThreadRoutine, (void*)id);
        usleep(150000); // Stagger admissions slightly for clear console readability
    }

    // Await completion of all patient lifecycles
    for (int i = 0; i < num_patients; i++) {
        pthread_join(threads[i], nullptr);
    }

    // Clean up synchronization primitives
    pthread_mutex_destroy(&resource_mutex);
    pthread_cond_destroy(&can_allocate_cond);

    cout << BOLD << GREEN;
    cout << "\n======================================================================\n";
    cout << " [EXECUTION COMPLETE] All patients treated and discharged safely.      \n";
    cout << " Zero deadlocks, zero race conditions, and complete system recovery.  \n";
    cout << "======================================================================\n" << RESET;

    return 0;
}
