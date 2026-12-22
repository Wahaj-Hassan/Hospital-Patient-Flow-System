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
