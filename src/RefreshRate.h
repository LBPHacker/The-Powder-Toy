#include <variant>

struct RefreshRateDefault
{
	int value = 60;
};
struct RefreshRateQueried
{
	int value;
};
using RefreshRate = std::variant<RefreshRateDefault, RefreshRateQueried>;
