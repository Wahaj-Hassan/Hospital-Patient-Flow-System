#include <iostream>
using namespace std;

// 2. Custom FIFO queue: used for patients, recources and external events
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
