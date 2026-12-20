cmake_minimum_required(VERSION 3.16)
project(trouter_host_tests C)
enable_testing()
add_executable(test_logic test_logic.c ../../components/router_logic/router_logic.c)
target_include_directories(test_logic PRIVATE ../../components/router_logic/include)
target_compile_options(test_logic PRIVATE -Wall -Wextra -Werror -fsanitize=address,undefined -g)
target_link_options(test_logic PRIVATE -fsanitize=address,undefined)
add_test(NAME logic COMMAND test_logic)

# reservations and port forwards with a stand-in for NVS and the NAT of lwIP
add_executable(test_tables test_tables.c ../../components/router_tables/dhcp_manager.c
               ../../components/router_tables/portmap.c ../../components/router_logic/router_logic.c)
target_include_directories(test_tables PRIVATE stubs ../../components/router_tables/include
                           ../../components/router_logic/include ../../components/settings/include)
target_compile_options(test_tables PRIVATE -Wall -Wextra -Werror -fsanitize=address,undefined -g)
target_link_options(test_tables PRIVATE -fsanitize=address,undefined)
add_test(NAME tables COMMAND test_tables)

add_executable(test_vpn test_vpn.c ../../components/router_logic/vpn_logic.c
               ../../components/router_logic/vpn_profile.c ../../components/router_logic/router_logic.c)
target_include_directories(test_vpn PRIVATE ../../components/router_logic/include)
target_compile_options(test_vpn PRIVATE -Wall -Wextra -Werror -fsanitize=address,undefined -g)
target_link_options(test_vpn PRIVATE -fsanitize=address,undefined)
add_test(NAME vpn COMMAND test_vpn)

# cJSON comes with ESP-IDF
if(DEFINED ENV{IDF_PATH})
    set(IDF $ENV{IDF_PATH})
else()
    set(IDF $ENV{HOME}/esp/esp-idf-v5.5.4)
endif()
add_executable(test_providers test_providers.c ../../components/vpn/providers_parse.c
               ../../components/router_logic/router_logic.c ${IDF}/components/json/cJSON/cJSON.c)
target_include_directories(test_providers PRIVATE ../../components/vpn ../../components/router_logic/include
                           ${IDF}/components/json/cJSON)
target_compile_options(test_providers PRIVATE -Wall -Wextra -fsanitize=address,undefined -g)
target_link_options(test_providers PRIVATE -fsanitize=address,undefined)
add_test(NAME providers COMMAND test_providers ${CMAKE_CURRENT_SOURCE_DIR}/../../providers.json)
