#include <vector>

// perfaudit: allow(all-pairs) there are never more than four corners
int pairs(const std::vector<int>& corners) {
    int count = 0;
    for (const int a : corners) {
        // Two at a time.
        // perfaudit: allow(all-pairs) there are never more than four corners
        for (const int b : corners) {
            count += a < b ? 1 : 0;
        }
    }
    return count;
}

int pairsWithoutAReason(const std::vector<int>& corners) {
    int count = 0;
    for (const int a : corners) {
        // perfaudit: allow(all-pairs)
        for (const int b : corners) {  // finds: all-pairs
            count += a < b ? 1 : 0;
        }
    }
    return count;
}
