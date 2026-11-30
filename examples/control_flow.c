#include <stdio.h>

void print_pair(int a, int b) {
    printf("pair: %d, %d\n", a, b);
}

int classify(int x) {
    int tag = 0;
    if (x >= 0)
        if (x == 0)
            tag = 10;
        else
            tag = 20;
    return tag;
}

int main(void) {
    int value = 10;
    {
        int value = 25;
        print_pair(value, classify(0));
    }

    int guard = 0;
    if (guard != 0 && (100 / guard) > 1) {
        return 1;
    }

    int acc = 0;
    for (int i = 1; i <= 12; i++) {
        if (i % 3 == 0 || i == 11) {
            acc += i;
        }
    }

    printf("outer=%d classify_neg=%d acc=%d\n", value, classify(-5), acc);
    return 0;
}
