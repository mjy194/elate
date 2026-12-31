#pragma once
#include <string_view>

int test_counter_backend(std::string_view bundle, std::string_view mode);
int test_counter_wnd(std::string_view bundle, std::string_view mode);
int test_multi_window(std::string_view filter = {});
