add_library(cnpy++ EXCLUDE_FROM_ALL)

target_sources(
        cnpy++
        PRIVATE
        src/cnpy++.cpp
        src/buffer.cpp
        src/c_interface.c

        PUBLIC
        FILE_SET headers TYPE HEADERS
        BASE_DIRS include
        FILES
          include/cnpy++.hpp
          include/cnpy++.h
          include/cnpy++/buffer.hpp
          include/cnpy++/map_type.hpp
          include/cnpy++/stride_iterator.hpp
          include/cnpy++/tuple_util.hpp
)

target_link_libraries(
        cnpy++ PRIVATE quest_qsvt_options quest_qsvt_warnings
               PUBLIC Boost::boost
               PUBLIC libzip::zip
)

