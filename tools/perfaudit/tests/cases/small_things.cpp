#include <string>
#include <vector>

std::size_t copied(const std::vector<std::string>& names) {
    std::size_t sum = 0;
    for (const std::string name : names) {  // finds: clang-tidy:performance-for-range-copy
        sum += name.size();
    }
    return sum;
}
