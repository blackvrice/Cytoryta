// Cytoryta::World + Cytoryta::Command 만 링크한 소비자
#include <cytoryta/base/Version.hpp>
#include <cytoryta/command/CommandBuffer.hpp>
#include <cytoryta/world/World.hpp>

#include <cstdio>
#include <string_view>

struct Hp {
    int value = 10;
};
CYTORYTA_COMPONENT(Hp, "consumer.hp", 1, cytoryta::ComponentFlags::None);

int main() {
    if (CYTORYTA_VERSION_MAJOR != 0 || CYTORYTA_VERSION_MINOR < 2 ||
        std::string_view(CYTORYTA_AXIONTELA_VERSION) != "0.3.0") {
        std::puts("unexpected version");
        return 1;
    }
    cytoryta::World world;
    cytoryta::CommandBuffer commands;
    for (int i = 0; i < 3; ++i) {
        commands.add(commands.create(), Hp{i});
    }
    if (!commands.apply(world)) {
        return 1;
    }
    int sum = 0;
    world.query<const Hp>().each([&](const Hp& hp) { sum += hp.value; });
    std::printf("consumer_world: %zu entities, sum %d\n", world.aliveCount(), sum);
    return sum == 3 ? 0 : 1;
}
