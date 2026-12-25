#include <iostream>
#include <sstream>
#include <vector>
#include <string>
#include <iomanip>
#include <chrono>
#include <random>
#include <stdexcept>
#include <algorithm>
using namespace std;

const int AGE = 20, WAIT_LIMIT = 60;
enum Status { FUTURE, WAITING, TREATING, DONE };
enum Type { FINISH, ARRIVAL, DOCTOR, ROOM, DETERIORATE };
void check(bool condition, string message) {
    if (!condition) {
        throw runtime_error(message);
    }
}

// 1. Custom min-heap: event sorting, treatment completions and patient ranking.
template <class T>
class MinHeap {
    vector<T> data = vector<T>(1);
public:
    bool empty() { return data.size() == 1; }
    T top() {
        if (empty()) {
            throw runtime_error("Empty heap");
        }
        return data[1];
    }
    void push(T x) {
        data.push_back(x);
        int i = (int)data.size() - 1;
        while (i > 1 && data[i] < data[i / 2]) {  //loop for heapify up
            swap(data[i], data[i / 2]);
            i = i / 2;
        }
    }
    T pop() {
        T result = top();
        data[1] = data.back();
        data.pop_back();
        int i = 1;
        int n = (int)data.size() - 1;
        while (2 * i <= n) {  // loop for heapify down
            int s = 2 * i;
            int r = s + 1;
            if (r <= n && data[r] < data[s]) {
                s = r;
            }
            if (!(data[s] < data[i])) {
                break;
            }
            swap(data[i], data[s]);
            i = s;
        }
        return result;
    }
};

// 2. Custom FIFO queue: arrivals and planned resource/patient changes.
// All external events are sorted once, then consumed from front to back.
template <class T>
class Queue {
    vector<T> data;
    int head = 0;
public:
    bool empty() { 
        return head == (int)data.size(); 
    }
    void push(T x) { 
        data.push_back(x); 
    }
    T front() {
        check(!empty(), "Empty queue");
        return data[head];
    }
    T pop() {
        T x = front();
        head++;
        return x;
    }
};

// 3. Custom singly linked list: patients currently waiting for treatment.
struct Node { 
    int index; 
    Node* next; 
};
class WaitingList {
public:
    Node* head = nullptr;
    WaitingList() = default;
    WaitingList(const WaitingList&) = delete;
    WaitingList& operator=(const WaitingList&) = delete;
    ~WaitingList() {
        while (head) {
            Node* temp = head;
            head = head->next;
            delete temp;
        }
    }
    void add(int i) { 
        head = new Node{i, head}; 
    }
    void remove(int i) {
        Node* previous = nullptr;
        Node* current = head;
        while (current && current->index != i) {
            previous = current;
            current = current->next;
        }
        check(current != nullptr, "Patient missing from waiting list");
        if (previous != nullptr) {
            previous->next = current->next;
        } else { 
            head = current->next;
        }
        delete current;
    }
};

struct Patient {
    int id, arrival, severity, need; // need: 1 general, 2 specialist
    int status = FUTURE, priority = 0, wait = 0, criticalAt = -1;
    int start = -1, finish = -1, doctor = -1, room = -1;
};
struct Resource {
    int id, capability, duration; // capability 2 can also handle need 1
    bool open = true;
    int patient = -1; // index of current patient; -1 means free
};
struct Event {
    int time, type, id, value = 0, order = 0;
    bool operator<(const Event& e) const {
        if (time != e.time) {
            return time < e.time;
        }
        if (type != e.type) {
            return type < e.type;
        }
        return order < e.order;
    }
};
struct Rank {
    int priority, arrival, id, index;
    bool operator<(const Rank& r) const {
        if (priority != r.priority) {
            return priority < r.priority;
        }
        if (arrival != r.arrival) {
            return arrival < r.arrival;
        }
        return id < r.id;
    }
};
struct Scenario {
    int simulationTime;
    vector<Patient> patients;
    vector<Resource> doctors, rooms;
    vector<Event> events;
};
struct Metrics {
    int started = 0, completed = 0, pending = 0, maxWait = 0, excessive = 0;
    int criticalStarted = 0, criticalPending = 0;
    double avgWait = 0, criticalResponse = 0, doctorUse = 0, roomUse = 0, ms = 0;
    long long inspections = 0, validations = 0;
};

int resourceIndex(const vector<Resource>& resources, int id) {
    for (int i = 0; i < (int)resources.size(); i++) {
        if (resources[i].id == id) {
            return i;
        }
    }
    return -1;
}

class Hospital {
    Queue<Event> upcoming; // external events in chronological order
    WaitingList waiting;
    MinHeap<Event> events; // treatment completions after initialization
    int clock = 0, serial = 0, simulationTime;
    bool ageing, trace;
    Metrics m;

    int patientIndex(int id) {
        for (int i = 0; i < (int)patients.size(); i++) {
            if (patients[i].id == id) {
                return i;
            }
        }
        return -1;
    }
    void validateResources(vector<Resource>& resources) {
        for (int i = 0; i < (int)resources.size(); i++) {
            Resource& r = resources[i];
            check(r.id > 0 && r.capability >= 1 && r.capability <= 2 && r.duration > 0 && r.duration <= 1000000 && r.patient == -1, "Invalid resource");
            check(resourceIndex(resources, r.id) == i, "Duplicate resource ID");
        }
    }
    void schedule(Event e) {
        e.order = serial++;
        events.push(e);
    }
    int priority(Patient& p) {
        if (!ageing || p.severity == 1) {
            return p.severity;
        }
        return max(2, p.severity - (clock - p.arrival) / AGE);
    }
    void refreshPriorities() {
        for (Node* node = waiting.head; node; node = node->next) {
            int i = node->index;
            Patient& p = patients[i];
            p.wait = clock - p.arrival;
            int rank = priority(p);
            if (trace && p.priority != rank) {
                cout << "T = " << clock << " Patient " << p.id << " Priority " << p.priority << " -> " << rank << " (wait " << p.wait << " min)\n";
            }
            p.priority = rank;
        }
    }
    // Best fit: preserve specialist capacity for patients who require it.
    int bestResource(vector<Resource>& resources, int need) {
        int best = -1;
        for (int i = 0; i < (int)resources.size(); i++) {
            Resource& r = resources[i];
            m.inspections++;
            if (!r.open || r.patient != -1 || r.capability < need) { continue; }
            if (best == -1 || r.capability < resources[best].capability || (r.capability == resources[best].capability && r.duration < resources[best].duration) || (r.capability == resources[best].capability && r.duration == resources[best].duration && r.id < resources[best].id)) {
                best = i;
            }
        }
        return best;
    }
    void start(int i, int d, int r) {
        Patient& p = patients[i];
        Resource& doc = doctors[d];
        Resource& room = rooms[r];
        check(p.status == WAITING, "Invalid allocation");
        waiting.remove(i);
        p.status = TREATING;
        p.start = clock;
        p.finish = clock + max(doc.duration, room.duration);
        p.doctor = d;
        p.room = r;
        doc.patient = room.patient = i;
        schedule({p.finish, FINISH, p.id});
        if (trace == true) {
            cout << "T = " << clock << " START P" << p.id << " Severity = " << p.severity << " Priority = " << p.priority << " Wait = " << p.wait << " D" << doc.id << " R" << room.id << " Until " << p.finish << '\n';
        }
    }
    void dispatch() {
        refreshPriorities();
        MinHeap<Rank> ranked;
        for (Node* node = waiting.head; node; node = node->next) {
            int i = node->index;
            Patient& p = patients[i];
            ranked.push({p.priority, p.arrival, p.id, i});
        }
        // A blocked high-priority patient does not prevent feasible lower ones.
        bool blocked[3] = {};
        while (!ranked.empty()) {
            int i = ranked.pop().index;
            Patient& p = patients[i];
            if (!trace && blocked[p.need]) {
                continue;
            }
            int d = bestResource(doctors, p.need), r = bestResource(rooms, p.need);
            if (d != -1 && r != -1) {
                start(i, d, r);
                verify();
            } else {
                blocked[p.need] = true;
                if (!trace) { 
                    continue; 
                }
                cout << "T = " << clock << " WAIT P" << p.id << " Priority = " << p.priority << " Wait = " << p.wait << ':';
                if (d == -1) {
                    cout << " No compatible free doctor;";
                }
                if (r == -1) {
                    cout << " No compatible free room;";
                }
                cout << (p.wait > WAIT_LIMIT ? " EXCESSIVE WAIT" : "") << '\n';
            }
        }
    }
    void apply(Event e) {
        if (e.type == DOCTOR || e.type == ROOM) {
            vector<Resource>& resources = e.type == DOCTOR ? doctors : rooms;
            Resource& r = resources[resourceIndex(resources, e.id)];
            r.open = e.value == 1; // Closure prevents new bookings, not ongoing care.
            if (trace == true) {
                cout << "T = " << clock << ' ' << (e.type == DOCTOR ? "Doctor D" : "Room R") << r.id << (r.open ? " Available" : " Unavailable") << '\n';
            }
            return;
        }
        int i = patientIndex(e.id);
        check(i != -1, "Unknown patient ID");
        Patient& p = patients[i];
        if (e.type == ARRIVAL) {
            check(p.status == FUTURE, "Duplicate arrival");
            p.status = WAITING;
            p.priority = p.severity;
            if (p.severity == 1) {
                p.criticalAt = clock;
            }
            waiting.add(i);
            if (trace == true) { 
                cout << "T = " << clock << " ARRIVAL P" << p.id << " Severity = " << p.severity << " Need = " << p.need << '\n';
            }
        } else if (e.type == FINISH) {
            check(p.status == TREATING && p.finish == clock, "Invalid completion");
            doctors[p.doctor].patient = rooms[p.room].patient = -1;
            p.status = DONE;
            if (trace == true) {
                cout << "T = " << clock << " FINISH P" << p.id << '\n';
            }
        } else if (p.status == WAITING && e.value < p.severity) {
            if (trace == true) {
                cout << "T = " << clock << " DETERIORATION P" << p.id << ' ' << p.severity << " -> " << e.value << '\n';
            }
            p.severity = e.value;
            if (p.severity == 1) {
                p.criticalAt = clock;
            }
        } else if (trace == true) {
            cout << "T = " << clock << " Deterioration P" << p.id << " not applicable\n";
        }
    }
    // Check the waiting list and active treatments after each event and allocation.
    void verify() {
        m.validations++;
        vector<bool> seen(patients.size(), false);
        for (Node* node = waiting.head; node; node = node->next) {
            int i = node->index;
            check(!seen.at(i), "Duplicate waiting patient");
            seen[i] = true;
        }
        int active = 0, busyDoctors = 0, busyRooms = 0;
        for (int i = 0; i < (int)patients.size(); i++) {
            Patient& p = patients[i];
            check(seen[i] == (p.status == WAITING), "Waiting list mismatch");
            if (p.status != TREATING) {
                continue;
            }
            active++;
            Resource& d = doctors.at(p.doctor);
            Resource& r = rooms.at(p.room);
            check(d.patient == i && r.patient == i, "Double-booking");
            check(d.capability >= p.need && r.capability >= p.need, "Incompatible resources");
            check(p.start >= p.arrival && p.start <= clock && p.finish >= clock, "Invalid treatment time");
        }
        // Count busy resources to catch any extra assignments.
        for (const Resource& d : doctors) {
            if (d.patient != -1) {
                busyDoctors++;
            }
        }
        for (const Resource& r : rooms) {
            if (r.patient != -1) {
                busyRooms++;
            }
        }
        check(busyDoctors == active && busyRooms == active, "Unmatched resource assignment");
    }
    void collectMetrics() {
        long long waits = 0, critical = 0, busy = 0;
        for (Patient& p : patients) {
            if (p.status == FUTURE) continue;
            p.wait = (p.start == -1 ? simulationTime : p.start) - p.arrival;
            waits += p.wait;
            m.maxWait = max(m.maxWait, p.wait);
            if (p.wait > WAIT_LIMIT) {
                m.excessive++;
            }
            if (p.start != -1) {
                m.started++;
                if (p.status == DONE) { 
                    m.completed++; 
                }
                busy += min(p.finish, simulationTime) - p.start;
                if (p.criticalAt != -1) {
                    m.criticalStarted++;
                    critical += p.start - p.criticalAt;
                }
            } else {
                m.pending++;
                if (p.criticalAt != -1) { 
                    m.criticalPending++; 
                }
                if (trace == true) {
                    bool doc = false, room = false;
                    for (const Resource& r : doctors) {
                        if (r.open && r.patient == -1 && r.capability >= p.need) { 
                            doc = true; 
                        }
                    }
                    for (const Resource& r : rooms) {
                        if (r.open && r.patient == -1 && r.capability >= p.need) { 
                            room = true; 
                        }
                    }
                    cout << "END P" << p.id << " still waiting " << p.wait << " min (cutoff)";
                    if (!doc) {
                        cout << "; No compatible free doctor";
                    }
                    if (!room) {
                        cout << "; No compatible free room";
                    }
                    if (doc && room) { 
                    cout << "; Observation window ended";
                    }
                    cout << (p.wait > WAIT_LIMIT ? " EXCESSIVE WAIT" : "") << '\n';
                }
            }
        }
        int arrived = m.started + m.pending;
        if (arrived) {
            m.avgWait = (double)waits / arrived;
        }
        if (m.criticalStarted) {
            m.criticalResponse = (double)critical / m.criticalStarted;
        }
        if (!doctors.empty()) {
            m.doctorUse = 100.0 * busy / simulationTime / doctors.size();
        }
        if (!rooms.empty()) {
            m.roomUse = 100.0 * busy / simulationTime / rooms.size();
        }
    }
public:
    vector<Patient> patients;
    vector<Resource> doctors, rooms;
    Hospital(const Scenario& s, bool useAgeing, bool show = false) {
        simulationTime = s.simulationTime;
        ageing = useAgeing;
        trace = show;
        patients = s.patients;
        doctors = s.doctors;
        rooms = s.rooms;
        check(simulationTime > 0 && simulationTime <= 1000000, "Invalid simulation time");
        validateResources(doctors);
        validateResources(rooms);
        for (int i = 0; i < (int)patients.size(); i++) {
            Patient& p = patients[i];
            check(p.arrival >= 0 && p.arrival < simulationTime && p.severity >= 1 && p.severity <= 5 && p.need >= 1 && p.need <= 2 && p.status == FUTURE && p.start == -1, "Invalid patient");
            check(p.id > 0 && patientIndex(p.id) == i, "Invalid or duplicate patient ID");
            schedule({p.arrival, ARRIVAL, p.id});
        }
        for (Event e : s.events) {
            check(e.time >= 0 && e.time < simulationTime, "Invalid event time");
            if (e.type == DETERIORATE) {
                int i = patientIndex(e.id);
                check(i != -1 && e.time >= patients[i].arrival && e.value >= 1 && e.value <= 5, "Invalid deterioration event");
            } else {
                check((e.type == DOCTOR || e.type == ROOM) && (e.value == 0 || e.value == 1), "Invalid event");
                check(resourceIndex(e.type == DOCTOR ? doctors : rooms, e.id) != -1, "Unknown resource ID");
            }
            schedule(e);
        }
        // Heap-sort the known events into the FIFO queue. The heap is now empty and is used only for dynamically scheduled completions.
        while (!events.empty()) {
            upcoming.push(events.pop());
        }
        verify();
    }
    Metrics run() {
        auto begin = chrono::steady_clock::now();
        // At a given minute, finish care and apply all external changes before dispatch.
        while (!upcoming.empty() || !events.empty()) {
            int nextExternal = upcoming.empty() ? simulationTime + 1 : upcoming.front().time;
            int nextFinish = events.empty() ? simulationTime + 1 : events.top().time;
            clock = min(nextExternal, nextFinish);
            if (clock > simulationTime) break;
            // Release completed treatments before processing external events.
            while (!events.empty() && events.top().time == clock) {
                apply(events.pop());
                verify();
            }
            while (!upcoming.empty() && upcoming.front().time == clock) {
                apply(upcoming.pop());
                verify();
            }
            if (clock < simulationTime) {
                dispatch();
            }
        }
        clock = simulationTime;
        refreshPriorities();
        verify();
        collectMetrics();
        m.ms = chrono::duration<double, milli>(chrono::steady_clock::now() - begin).count();
        return m;
    }
};

// Mandatory case: 3 long-waiting patients, unavailable specialist, critical
// arrival, deterioration, general doctor opening and a room closing.
Scenario combined() {
    Scenario s;
    s.simulationTime = 150;
    // Patients: ID, arrival time, severity, requirement
    s.patients.push_back({101, 0, 5, 1});
    s.patients.push_back({102, 0, 4, 1});
    s.patients.push_back({103, 0, 5, 1});
    s.patients.push_back({201, 65, 1, 2});
    s.patients.push_back({202, 68, 4, 1});
    // Doctors: ID, capability, duration, availability
    s.doctors.push_back({1, 1, 10, false});
    s.doctors.push_back({2, 2, 10, false});
    // Rooms: ID, capability, duration, availability
    s.rooms.push_back({1, 1, 10, true});
    s.rooms.push_back({2, 2, 10, true});
    s.rooms.push_back({3, 1, 10, true});
    // Events: time, event type, ID, value
    s.events.push_back({70, DOCTOR, 1, 1});        // Doctor 1 becomes available
    s.events.push_back({70, ROOM, 3, 0});          // Room 3 closes
    s.events.push_back({70, DETERIORATE, 202, 1}); // Patient 202 becomes critical
    s.events.push_back({95, DOCTOR, 2, 1});        // Doctor 2 becomes available
    s.events.push_back({100, ROOM, 3, 1});         // Room 3 reopens
    return s;
}

// Reproducible synthetic workload; resources vary with dataset size.
Scenario generate(int n, unsigned seed = 42) {
    mt19937 rng(seed);
    int d;
    int simulationTime;
    // Determine number of doctors and simulation duration
    if (n <= 10) {
        d = 2;
        simulationTime = 240;
    }
    else if (n <= 100) {
        d = 4;
        simulationTime = 400;
    }
    else {
        d = 8;
        simulationTime = 1600;
    }
    Scenario s;
    s.simulationTime = simulationTime;
    // Generate patients
    for (int i = 1; i <= n; i++) {
        int arrival = rng() % 180;
        int severity = 1 + rng() % 5;
        int need;
        if (rng() % 4 == 0) { need = 2; }
        else { need = 1; }
        s.patients.push_back({i, arrival, severity, need});
    }
    // Generate doctors
    for (int i = 1; i <= d; i++) {
        int capability;
        int duration = 6 + i % 5;
        if (i > d * 2 / 3) { capability = 2; }
        else { capability = 1; }
        s.doctors.push_back({i, capability, duration});
    }
    // Generate rooms
    for (int i = 1; i <= d + 1; i++) {
        int capability;
        int duration = 7 + i % 5;
        if (i > (d + 1) * 2 / 3) { capability = 2; }
        else { capability = 1; }
        s.rooms.push_back({i, capability, duration});
    }
    // Dynamic resource events
    s.events.push_back({30, DOCTOR, d, 0});
    s.events.push_back({45, ROOM, d + 1, 0});
    s.events.push_back({80, DOCTOR, d, 1});
    s.events.push_back({90, ROOM, d + 1, 1});
    // Patient deterioration event
    if (n > 0) {
        int time = s.patients[0].arrival + 1;
        s.events.push_back({time, DETERIORATE, 1, 1});
    }
    return s;
}

void printMetrics(string label, Metrics m) {
    cout << left << setw(14) << label << right << setw(8) << m.started << setw(8) << m.completed << setw(8) << m.pending << setw(10) << fixed << setprecision(2) << m.avgWait << setw(8) << m.maxWait;
    if (m.criticalStarted) {
        cout << setw(10) << m.criticalResponse;
    }
    else {
        cout << setw(10) << "N/A";
    }
    cout << setw(9) << m.criticalPending << setw(9) << m.doctorUse << setw(9) << m.roomUse << setw(8) << m.excessive << setw(12) << m.inspections << setw(10) << m.validations << setw(11) << setprecision(3) << m.ms << '\n';
}
string winner(double a, double b) {
    if (a == b) { return "Tie"; }
    return a < b ? "Severity only" : "With ageing";
}

void compare(const Scenario& s, string name) {
    cout << "\n" << name << " | " << s.patients.size() << " patients, " << s.doctors.size() << " doctors, " << s.rooms.size() << " rooms, " << s.simulationTime << " minutes\n";
    cout << left << setw(14) << "Strategy" << right << setw(8) << "Started" << setw(8) << "Done" << setw(8) << "Pending" << setw(10) << "AvgWait" << setw(8) << "MaxWait" << setw(10) << "CritResp" << setw(9) << "CritPend" << setw(9) << "Doc%" << setw(9) << "Room%" << setw(8) << "Wait>60" << setw(12) << "Inspections" << setw(10) << "Checks" << setw(11) << "Run ms" << '\n';
    Hospital baseline(s,false), proposed(s,true);
    Metrics a = baseline.run(), b = proposed.run();
    printMetrics("Severity only", a);
    printMetrics("With ageing", b);
    cout << "  Lower average wait: " << winner(a.avgWait, b.avgWait) << "; lower maximum wait: " << winner(a.maxWait, b.maxWait) << "; fewer excessive waits: " << winner(a.excessive, b.excessive) << '\n';
    if (a.criticalStarted && b.criticalStarted) {
        cout << "  Lower critical response: " << winner(a.criticalResponse, b.criticalResponse) << '\n';
    }
    cout << "  Higher doctor utilization: " << winner(-a.doctorUse, -b.doctorUse) << "; higher room utilization: " << winner(-a.roomUse, -b.roomUse) << '\n';
    cout << "  Compare pending counts too: short observed waits do not guarantee treatment.\n";
}

// The menu and the original tests use the same scenarios.
Scenario example(int choice) {
    Scenario s{50, {{1,0,3,1}}, {{1,1,10}}, {{1,1,10}}, {}};
    switch (choice) {
        case 1: // Critical arrival
            s.patients = {{1,0,4,1},{2,1,4,1},{3,2,1,1}};
            break;
        case 2: // Waiting patient deteriorates
            s.patients = {{1,0,4,1},{2,1,5,1},{3,1,2,1}};
            s.events = {{3,DETERIORATE,2,1}};
            break;
        case 3: // Doctor becomes available
            s.doctors[0].open = false;
            s.events = {{5,DOCTOR,1,1}};
            break;
        case 4: // Room closes during treatment and later reopens
            s.patients = {{1,0,1,1},{2,1,2,1}};
            s.events = {{2,ROOM,1,0},{20,ROOM,1,1}};
            break;
        case 5: // Same severity and arrival time
            s.patients = {{8,0,3,1},{3,0,3,1}};
            break;
        case 6: // Excessive waiting
            s.simulationTime = 100;
            s.doctors[0].open = false;
            s.patients = {{1,0,5,1},{2,65,2,1}};
            s.events = {{70,DOCTOR,1,1}};
            break;
    }
    return s;
}

void capacityTest() {
    Scenario s = generate(100);
    cout << "\nCAPACITY TEST: identical patients, simulation time and external events\n";
    for (int scale = 1; scale <= 2; ++scale) {
        compare(s, "Capacity " + to_string(scale));
        if (scale == 2) {
            break;
        }
        s.doctors.push_back({(int)s.doctors.size()+1, 1, 8});
        s.doctors.push_back({(int)s.doctors.size()+1, 2, 8});
        s.rooms.push_back({(int)s.rooms.size()+1, 1, 8});
        s.rooms.push_back({(int)s.rooms.size()+1, 2, 8});
    }
}

// Option 7 runs each test independently so an expected error does not close the menu.
bool testScenario(const Scenario& s, string name, int completed, int pending, int excessive, int maxWait) {
    cout << "\n" << name << '\n';
    cout << "Expected: Completed = " << completed << ", Pending = " << pending
         << ", Excessive = " << excessive << ", Max wait = " << maxWait << " min\n";
    try {
        Hospital h(s, true);
        Metrics m = h.run();
        cout << "Actual:   Completed = " << m.completed << ", Pending = " << m.pending
             << ", Excessive = " << m.excessive << ", Max wait = " << m.maxWait << " min\n";
        bool passed = m.completed == completed && m.pending == pending &&
                      m.excessive == excessive && m.maxWait == maxWait;
        cout << (passed ? "PASS\n" : "FAIL\n");
        return passed;
    } catch (const exception& e) {
        cout << "Actual:   " << e.what() << "\nFAIL\n";
        return false;
    }
}

bool testInvalid(const Scenario& s, string name, string expected) {
    cout << "\n" << name << "\nExpected: " << expected << '\n';
    try {
        Hospital h(s, true);
        h.run();
    } catch (const exception& e) {
        cout << "Actual:   " << e.what() << '\n';
        bool passed = expected == e.what();
        cout << (passed ? "PASS\n" : "FAIL\n");
        return passed;
    }
    cout << "Actual:   Invalid input accepted\nFAIL\n";
    return false;
}

void runTestCases() {
    int passed = 0;
    Scenario base{100, {{1,0,5,1}}, {{1,1,10}}, {{1,1,10}}, {}};
    Scenario s = base;

    cout << "\n========== BOUNDARY TESTS ==========\n";
    s.doctors[0].open = false;
    s.events = {{59,DOCTOR,1,1}};
    passed += testScenario(s, "Wait just below the limit (59 min)", 1, 0, 0, 59);
    s.events = {{60,DOCTOR,1,1}};
    passed += testScenario(s, "Wait exactly at the limit (60 min)", 1, 0, 0, 60);
    s.events = {{61,DOCTOR,1,1}};
    passed += testScenario(s, "Wait just above the limit (61 min)", 1, 0, 1, 61);
    s = base;
    s.simulationTime = 10;
    passed += testScenario(s, "Treatment finishes exactly at the cutoff", 1, 0, 0, 0);

    cout << "\n========== EMPTY INPUT TESTS ==========\n";
    s = base;
    s.patients.clear();
    passed += testScenario(s, "No patients", 0, 0, 0, 0);
    s.doctors.clear();
    s.rooms.clear();
    passed += testScenario(s, "No patients, doctors, rooms or events", 0, 0, 0, 0);

    cout << "\n========== INVALID INPUT TESTS ==========\n";
    s = base;
    s.simulationTime = 0;
    passed += testInvalid(s, "Zero simulation time", "Invalid simulation time");
    s = base;
    s.patients[0].severity = 6;
    passed += testInvalid(s, "Severity outside 1-5", "Invalid patient");
    s = base;
    s.patients.push_back({1,5,2,1});
    passed += testInvalid(s, "Duplicate patient ID", "Invalid or duplicate patient ID");
    s = base;
    s.doctors[0].duration = 0;
    passed += testInvalid(s, "Zero treatment duration", "Invalid resource");

    cout << "\n========== INFEASIBLE TESTS ==========\n";
    s = base;
    s.doctors.clear();
    passed += testScenario(s, "No doctors", 0, 1, 1, 100);
    s = base;
    s.rooms.clear();
    passed += testScenario(s, "No treatment rooms", 0, 1, 1, 100);
    s = base;
    s.patients = {{1,0,1,2},{2,1,4,1}};
    s.rooms[0].capability = 2;
    passed += testScenario(s, "No specialist for P1, general patient P2 can proceed", 1, 1, 1, 100);

    cout << "\nTests passed: " << passed << " / 13\n";
}

void showMenu() {
    cout << "\n========== HOSPITAL EMERGENCY DEPARTMENT ==========\n"
         << "1. Critical arrival and waiting patient deterioration\n"
         << "2. Doctor availability and treatment room closure\n"
         << "3. Equal severity and excessive waiting\n"
         << "4. Mandatory combined scenario (specialist unavailable)\n"
         << "5. Compare severity only vs ageing (10, 100, 1000 patients)\n"
         << "6. Capacity test (100 patients)\n"
         << "7. Boundary, empty, invalid and infeasible test cases\n"
         << "Choose 1-7 or press Enter to exit: ";
}

void runScenario(const Scenario& s, string name) {
    cout << "\n" << name << " | " << s.simulationTime << " minutes\n";
    Hospital h(s, true, true);
    Metrics m = h.run();
    cout << "Started: " << m.started << " | Completed: " << m.completed << " | Still waiting: " << m.pending << " | Wait > " << WAIT_LIMIT << " min: " << m.excessive << '\n';
}

int main() {
    try {
        while (true) {
            showMenu();
            string line;
            if (!getline(cin, line) || line.empty()) break;
            istringstream input(line);
            int choice;
            char extra;
            if (!(input >> choice) || input >> extra || choice < 1 || choice > 7) {
                cout << "Enter a number from 1 to 7.\n";
                continue;
            }
            switch (choice) {
                case 1:
                    runScenario(example(1), "Critical arrival");
                    runScenario(example(2), "Patient deterioration");
                    break;
                case 2:
                    runScenario(example(3), "Doctor becomes available");
                    runScenario(example(4), "Room closes and reopens");
                    break;
                case 3:
                    runScenario(example(5), "Equal severity");
                    runScenario(example(6), "Excessive waiting");
                    break;
                case 4:
                    runScenario(combined(), "Mandatory combined scenario");
                    break;
                case 5:
                    for (int n : {10, 100, 1000}) {
                        compare(generate(n), "Synthetic workload");
                    }
                    break;
                case 6:
                    capacityTest();
                    break;
                case 7:
                    runTestCases();
                    break;
            }
        }
    } catch (const exception& e) {
        cerr << "ERROR: " << e.what() << '\n';
        return 1;
    }
    return 0;
}
