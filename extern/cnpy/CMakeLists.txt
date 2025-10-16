add_library(cnpy STATIC)
add_library(quest_qsvt::cnpy ALIAS cnpy)
target_link_libraries(cnpy PRIVATE quest_qsvt_options)
target_link_libraries(cnpy PUBLIC zlib-ng::zlib)

target_sources(
        cnpy
        PUBLIC
        FILE_SET headers TYPE HEADERS
        FILES
            cnpy.h

        PRIVATE
            cnpy.cpp
)