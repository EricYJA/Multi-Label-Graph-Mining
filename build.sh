source tbb2020/bin/tbbvars.sh intel64
make -j$(nproc) CC=g++-10 all
# bin/test