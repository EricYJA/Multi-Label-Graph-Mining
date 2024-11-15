#!/bin/bash

# Source the Intel TBB environment
source tbb2020/bin/tbbvars.sh intel64

# Use the first command-line argument as the make target
MAKE_TARGET=$1

# Use the input in the make command
make -j$(nproc) CC=g++-10 $MAKE_TARGET

# bin/test