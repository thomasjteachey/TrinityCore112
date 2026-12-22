"""Run python test_mailbox.py <Mados source root> in an x64 MSVC shell."""
from pathlib import Path
from subprocess import run
from tempfile import TemporaryDirectory
import sys


def test(root):
    wxl = root / "Engine/Source/Gx/CGxDeviceVulkan/wxl"
    swap = (wxl / "src/vulkan/context/Swapchain.cpp").read_text(encoding="utf-8")
    first = swap.index("    static VkPresentModeKHR PickPresentMode(")
    last = swap.index("    /**", first)
    helpers = swap[first:last]
    source = r"""
#include <cassert>
#include <vector>
#include <algorithm>
#include <vulkan/vulkan_core.h>
""" + helpers + r"""
int main() {
    constexpr auto fifo = VK_PRESENT_MODE_FIFO_KHR;
    constexpr auto mailbox = VK_PRESENT_MODE_MAILBOX_KHR;
    constexpr auto immediate = VK_PRESENT_MODE_IMMEDIATE_KHR;
    constexpr auto relaxed = VK_PRESENT_MODE_FIFO_RELAXED_KHR;
    const char* why = nullptr;
    for (unsigned mask = 0; mask < 8; ++mask) {
        std::vector<VkPresentModeKHR> modes = {fifo};
        if (mask & 1) modes.push_back(immediate);
        if (mask & 2) modes.push_back(mailbox);
        if (mask & 4) modes.push_back(relaxed);
        std::sort(modes.begin(), modes.end());
        do {
            const auto vsync = (mask & 2) ? mailbox : fifo;
            assert(PickPresentMode(true, modes, why) == vsync && why && *why);
            assert(PickPresentMode(false, modes, why) == ((mask & 1) ? immediate : vsync));
        } while (std::next_permutation(modes.begin(), modes.end()));
    }
    assert(PickPresentMode(true, {}, why) == fifo);
    assert(PickPresentMode(false, {}, why) == fifo);
    assert(RetryWithFifo(mailbox, VK_ERROR_INITIALIZATION_FAILED));
    assert(RetryWithFifo(mailbox, VK_ERROR_OUT_OF_DEVICE_MEMORY));
    for (auto result : {VK_SUCCESS, VK_ERROR_DEVICE_LOST, VK_ERROR_SURFACE_LOST_KHR,
                        VK_ERROR_OUT_OF_HOST_MEMORY, VK_ERROR_NATIVE_WINDOW_IN_USE_KHR}) {
        assert(!RetryWithFifo(mailbox, result));
    }
    assert(!RetryWithFifo(fifo, VK_ERROR_INITIALIZATION_FAILED));
    assert(!RetryWithFifo(immediate, VK_ERROR_INITIALIZATION_FAILED));
}
"""
    with TemporaryDirectory() as tmp:
        p = Path(tmp)
        (p / "test.cpp").write_text(source, encoding="utf-8")
        run(["cl", "/nologo", "/O2", "/std:c++17", "/EHsc",
             f"/I{wxl/'third_party/vulkan-headers'}", "test.cpp"], cwd=p, check=True)
        run([p / "test.exe"], cwd=p, check=True)
    print("VSync modes, driver ordering, unavailable modes and FIFO retry checks passed")


if __name__ == "__main__":
    test(Path(sys.argv[1]))
