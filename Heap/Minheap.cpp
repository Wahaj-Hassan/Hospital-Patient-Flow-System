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
