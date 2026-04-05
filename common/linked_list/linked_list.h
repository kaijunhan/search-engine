// doubly linked list

template <typename T>
struct Node {
    T data;
    Node *prev;
    Node *next;

    Node(T val) : data(val), prev(nullptr), next(nullptr) {}
};

template <typename T>
class List {
  public:
    Node<T> *head = nullptr;
    Node<T> *tail = nullptr;

    List() : head(nullptr), tail(nullptr) {}

    Node<T> *push_front(T val) {
        Node<T> *newNode = new Node<T>(val);
        if (!head) {
            head = tail = newNode;
        } else {
            newNode->next = head;
            head->prev = newNode;
            head = newNode;
        }
        return newNode;
    }

    void pop_back() {
        if (!tail)
            return;

        Node<T> *temp = tail;
        if (head == tail) {
            head = tail = nullptr;
        } else {
            tail = tail->prev;
            tail->next = nullptr;
        }
        delete temp;
    }

    void move_to_front(Node<T> *node) {
        if (node == head)
            return;

        if (node->prev) {
            node->prev->next = node->next;
        }
        if (node->next) {
            node->next->prev = node->prev;
        }
        if (node == tail) {
            tail = node->prev;
        }
        node->next = head;
        node->prev = nullptr;
        head->prev = node;
        head = node;
    }

    ~List() {
        Node<T> *curr = head;
        while (curr) {
            Node<T> *next = curr->next;
            delete curr;
            curr = next;
        }
    }
};