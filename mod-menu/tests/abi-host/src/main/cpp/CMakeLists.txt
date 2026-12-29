cmake_minimum_required(VERSION 3.22.1)
project(abi_fixture LANGUAGES C)
add_library(abi_probe SHARED probe.c)
