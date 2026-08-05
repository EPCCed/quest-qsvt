cmake_minimum_required(VERSION 3.28)
project(autodiff_consumer LANGUAGES CXX)

find_package(autodiff CONFIG REQUIRED)

if(NOT TARGET autodiff::autodiff)
	message(FATAL_ERROR "missing installed target autodiff::autodiff")
endif()
