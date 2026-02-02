# Distributed under the OSI-approved BSD 3-Clause License.  See accompanying
# file Copyright.txt or https://cmake.org/licensing for details.

cmake_minimum_required(VERSION 3.5)

file(MAKE_DIRECTORY
  "/home/sharon/esp/esp-idf/components/bootloader/subproject"
  "/home/sharon/dev/ESP32S3/ILI9341/build/bootloader"
  "/home/sharon/dev/ESP32S3/ILI9341/build/bootloader-prefix"
  "/home/sharon/dev/ESP32S3/ILI9341/build/bootloader-prefix/tmp"
  "/home/sharon/dev/ESP32S3/ILI9341/build/bootloader-prefix/src/bootloader-stamp"
  "/home/sharon/dev/ESP32S3/ILI9341/build/bootloader-prefix/src"
  "/home/sharon/dev/ESP32S3/ILI9341/build/bootloader-prefix/src/bootloader-stamp"
)

set(configSubDirs )
foreach(subDir IN LISTS configSubDirs)
    file(MAKE_DIRECTORY "/home/sharon/dev/ESP32S3/ILI9341/build/bootloader-prefix/src/bootloader-stamp/${subDir}")
endforeach()
if(cfgdir)
  file(MAKE_DIRECTORY "/home/sharon/dev/ESP32S3/ILI9341/build/bootloader-prefix/src/bootloader-stamp${cfgdir}") # cfgdir has leading slash
endif()
