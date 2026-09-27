#include <h5pp/h5pp.h>

int main() {
    unsigned major = 0, minor = 0, release = 0;
    return H5get_libversion(&major, &minor, &release) >= 0 ? 0 : 1;
}
