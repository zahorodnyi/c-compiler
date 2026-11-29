#include <stdio.h>

int factorial(int n) {
    if (n <= 1) {
        return 1;
    }
    return n * factorial(n - 1);
}

int main(void) {
    int sum = 2 + 3 * 4;
    for (int i = 1; i <= 5; i++) {
        sum += factorial(i);
    }
    printf("result = %d\n", sum);
    return 0;
}
