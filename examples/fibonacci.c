#include <stdio.h>

int fib_rec(int n) {
    if (n <= 1) {
        return n;
    }
    return fib_rec(n - 1) + fib_rec(n - 2);
}

int fib_iter(int n) {
    if (n <= 1) {
        return n;
    }
    int prev = 0;
    int curr = 1;
    int i = 2;
    while (i <= n) {
        int next = prev + curr;
        prev = curr;
        curr = next;
        i++;
    }
    return curr;
}

int main(void) {
    for (int i = 0; i <= 10; i++) {
        printf("fib(%d) = %d / %d\n", i, fib_rec(i), fib_iter(i));
    }
    return 0;
}
