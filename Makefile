ROOT_DIR:=$(shell dirname $(realpath $(firstword $(MAKEFILE_LIST))))
LDFLAGS=-L/usr/local/lib -lpthread -latomic -Ltbb2020/lib/intel64/gcc4.8 -ltbb -lsqlite3
BLISS_LDFLAGS=-L$(ROOT_DIR)/core/bliss-0.77/ -lbliss -Wl,-rpath,$(ROOT_DIR)/core/bliss-0.77
CFLAGS=-O0 -g -std=c++2a -Wall -Wextra -Wpedantic -fPIC -fconcepts -I$(ROOT_DIR)/core/ -Itbb2020/include -I/usr/include/sqlite3 -DINFO
OBJ=core/DataGraph.o core/Graph.o core/PO.o core/utils.o core/PatternGenerator.o core/pattern_analyzer.o $(ROOT_DIR)/core/showg.o 
OUTDIR=bin/
CC=g++

all: bliss fsm-multi fsm-multi-batched test-bliss convert_data fsm-multi-abstract fsm-multi-batched-OOC fsm-multi-batched-OOC-db fsm-multi-sumpa fsm-multi-batched-OOC-fs fsm-multi-batched-OOC-fs-auto fsm-multi-oom

tests: test-bliss test-multi-label test-memavailable test-analyzed-pattern test-bliss-perm test-bliss-hash-collision test-extension-detection test-remove-vertices test-canonical-labeling-key test-gen-comp-subgraph test-out-of-core test-out-of-core-batched test-bliss-mem-leak test-bitmap-single-thread test-bitmap-multi-thread test-bitmap-multi-thread-random test-bitmap-multi-thread-random-1 test-bitmap-multi-thread-overhead

core/roaring.o: core/roaring/roaring.c
	gcc -c core/roaring/roaring.c -o $@ -O3 -Wall -Wextra -Wpedantic -fPIC 

%.o: %.cc
	$(CC) -c $? -o $@ $(CFLAGS) $(LDFLAGS)

fsm-multi: apps/fsm-multi.cc $(OBJ) core/roaring.o bliss
	$(CC) apps/fsm-multi.cc $(OBJ) core/roaring.o -o $(OUTDIR)/$@ $(BLISS_LDFLAGS) $(LDFLAGS) $(CFLAGS)

fsm-multi-sumpa: apps/fsm-multi-sumpa.cc $(OBJ) core/roaring.o bliss
	$(CC) apps/fsm-multi-sumpa.cc $(OBJ) core/roaring.o -o $(OUTDIR)/$@ $(BLISS_LDFLAGS) $(LDFLAGS) $(CFLAGS)

fsm-multi-batched: apps/fsm-multi-batched.cc $(OBJ) core/roaring.o bliss
	$(CC) apps/fsm-multi-batched.cc $(OBJ) core/roaring.o -o $(OUTDIR)/$@ $(BLISS_LDFLAGS) $(LDFLAGS) $(CFLAGS)

fsm-multi-batched-OOC: apps/fsm-multi-batched-OOC.cc $(OBJ) core/roaring.o bliss
	$(CC) apps/fsm-multi-batched-OOC.cc $(OBJ) core/roaring.o -o $(OUTDIR)/$@ $(BLISS_LDFLAGS) $(LDFLAGS) $(CFLAGS)

fsm-multi-batched-OOC-db: apps/fsm-multi-batched-OOC-db.cc $(OBJ) core/roaring.o bliss
	$(CC) apps/fsm-multi-batched-OOC-db.cc $(OBJ) core/roaring.o -o $(OUTDIR)/$@ $(BLISS_LDFLAGS) $(LDFLAGS) $(CFLAGS)

fsm-multi-batched-OOC-fs: apps/fsm-multi-batched-OOC-fs.cc $(OBJ) core/roaring.o bliss
	$(CC) apps/fsm-multi-batched-OOC-fs.cc $(OBJ) core/roaring.o -o $(OUTDIR)/$@ $(BLISS_LDFLAGS) $(LDFLAGS) $(CFLAGS)

fsm-multi-batched-OOC-fs-auto: apps/fsm-multi-batched-OOC-fs-auto.cc $(OBJ) core/roaring.o bliss
	$(CC) apps/fsm-multi-batched-OOC-fs-auto.cc $(OBJ) core/roaring.o -o $(OUTDIR)/$@ $(BLISS_LDFLAGS) $(LDFLAGS) $(CFLAGS)

fsm-multi-oom: apps/fsm-multi-oom.cc $(OBJ) core/roaring.o bliss
	$(CC) apps/fsm-multi-oom.cc $(OBJ) core/roaring.o -o $(OUTDIR)/$@ $(BLISS_LDFLAGS) $(LDFLAGS) $(CFLAGS)

fsm-multi-abstract: apps/fsm-multi-abstract.cc $(OBJ) core/roaring.o bliss
	$(CC) apps/fsm-multi-abstract.cc $(OBJ) core/roaring.o -o $(OUTDIR)/$@ $(BLISS_LDFLAGS) $(LDFLAGS) $(CFLAGS)

freq-pattern-comp: apps/freq-pattern-comp.cpp $(OBJ) core/roaring.o bliss
	$(CC) apps/freq-pattern-comp.cpp $(OBJ) core/roaring.o -o $(OUTDIR)/$@ $(BLISS_LDFLAGS) $(LDFLAGS) $(CFLAGS)

existence-query: apps/existence-query.cc $(OBJ) bliss
	$(CC) apps/existence-query.cc $(OBJ) -o $(OUTDIR)/$@ $(BLISS_LDFLAGS) $(LDFLAGS) $(CFLAGS)

enumerate: apps/enumerate.cc $(OBJ) bliss
	$(CC) apps/enumerate.cc $(OBJ) -o $(OUTDIR)/$@ $(BLISS_LDFLAGS) $(LDFLAGS) $(CFLAGS)

count: apps/count.cc $(OBJ) bliss
	$(CC) apps/count.cc $(OBJ) -o $(OUTDIR)/$@ $(BLISS_LDFLAGS) $(LDFLAGS) $(CFLAGS)

output: apps/output.cc $(OBJ) bliss
	$(CC) apps/output.cc $(OBJ) -o $(OUTDIR)/$@ $(BLISS_LDFLAGS) $(LDFLAGS) $(CFLAGS)

test: core/test.cc $(OBJ) core/DataConverter.o core/roaring.o bliss
	$(CC) core/test.cc -DTESTING $(OBJ) core/DataConverter.o core/roaring.o -o $(OUTDIR)/$@ $(BLISS_LDFLAGS) $(LDFLAGS) -lUnitTest++ $(CFLAGS)

convert_data: core/convert_data.cc core/DataConverter.o core/utils.o
	$(CC) -o $(OUTDIR)/$@ $? $(LDFLAGS) $(CFLAGS)

test-bliss-perm: tests/test-bliss-perm.cc $(OBJ) core/roaring.o bliss
	$(CC) -g tests/test-bliss-perm.cc $(OBJ) core/roaring.o -o $(OUTDIR)/$@ $(BLISS_LDFLAGS) $(LDFLAGS) $(CFLAGS)

test-bliss: tests/test-bliss.cc $(OBJ) core/roaring.o bliss
	$(CC) -g tests/test-bliss.cc $(OBJ) core/roaring.o -o $(OUTDIR)/$@ $(BLISS_LDFLAGS) $(LDFLAGS) $(CFLAGS)

test-multi-label: tests/test-multi-label.cc $(OBJ) core/roaring.o bliss
	$(CC) -g tests/test-multi-label.cc $(OBJ) core/roaring.o -o $(OUTDIR)/$@ $(BLISS_LDFLAGS) $(LDFLAGS) $(CFLAGS)

test-memavailable: tests/test-memavailable.cc
	$(CC) -g $? -o $(OUTDIR)/$@ $(LDFLAGS) $(CFLAGS)

test-analyzed-pattern: tests/test-analyzed-pattern.cc $(OBJ) core/roaring.o bliss
	$(CC) -g tests/test-analyzed-pattern.cc $(OBJ) core/roaring.o -o $(OUTDIR)/$@ $(BLISS_LDFLAGS) $(LDFLAGS) $(CFLAGS)

test-bliss-hash-collision: tests/test-bliss-hash-collision.cc $(OBJ) core/roaring.o bliss
	$(CC) -g tests/test-bliss-hash-collision.cc $(OBJ) core/roaring.o -o $(OUTDIR)/$@ $(BLISS_LDFLAGS) $(LDFLAGS) $(CFLAGS)

test-extension-detection: tests/test-extension-detection.cc $(OBJ) core/roaring.o bliss
	$(CC) -g tests/test-extension-detection.cc $(OBJ) core/roaring.o -o $(OUTDIR)/$@ $(BLISS_LDFLAGS) $(LDFLAGS) $(CFLAGS)

test-remove-vertices: tests/test-remove-vertices.cc $(OBJ) core/roaring.o bliss
	$(CC) -g tests/test-remove-vertices.cc $(OBJ) core/roaring.o -o $(OUTDIR)/$@ $(BLISS_LDFLAGS) $(LDFLAGS) $(CFLAGS)

test-canonical-labeling-key: tests/test-canonical-labeling-key.cc $(OBJ) core/roaring.o bliss
	$(CC) -g tests/test-canonical-labeling-key.cc $(OBJ) core/roaring.o -o $(OUTDIR)/$@ $(BLISS_LDFLAGS) $(LDFLAGS) $(CFLAGS)

test-gen-comp-subgraph: tests/test-gen-comp-subgraph.cc $(OBJ) core/roaring.o bliss
	$(CC) -g tests/test-gen-comp-subgraph.cc $(OBJ) core/roaring.o -o $(OUTDIR)/$@ $(BLISS_LDFLAGS) $(LDFLAGS) $(CFLAGS)

test-out-of-core: tests/test-out-of-core.cc $(OBJ) core/roaring.o bliss
	$(CC) -g tests/test-out-of-core.cc $(OBJ) core/roaring.o -o $(OUTDIR)/$@ $(BLISS_LDFLAGS) $(LDFLAGS) $(CFLAGS)

test-out-of-core-batched: tests/test-out-of-core-batched.cc $(OBJ) core/roaring.o bliss
	$(CC) -g tests/test-out-of-core-batched.cc $(OBJ) core/roaring.o -o $(OUTDIR)/$@ $(BLISS_LDFLAGS) $(LDFLAGS) $(CFLAGS)

test-bliss-mem-leak: tests/test-bliss-mem-leak.cc $(OBJ) core/roaring.o bliss
	$(CC) -g tests/test-bliss-mem-leak.cc $(OBJ) core/roaring.o -o $(OUTDIR)/$@ $(BLISS_LDFLAGS) $(LDFLAGS) $(CFLAGS)

test-bitmap-single-thread: tests/test-bitmap-single-thread.cc $(OBJ) core/roaring.o bliss
	$(CC) -g tests/test-bitmap-single-thread.cc $(OBJ) core/roaring.o -o $(OUTDIR)/$@ $(BLISS_LDFLAGS) $(LDFLAGS) $(CFLAGS)

test-bitmap-multi-thread: tests/test-bitmap-multi-thread.cc $(OBJ) core/roaring.o bliss
	$(CC) -g tests/test-bitmap-multi-thread.cc $(OBJ) core/roaring.o -o $(OUTDIR)/$@ $(BLISS_LDFLAGS) $(LDFLAGS) $(CFLAGS)

test-bitmap-multi-thread-overhead: tests/test-bitmap-multi-thread-overhead.cc $(OBJ) core/roaring.o bliss
	$(CC) -g tests/test-bitmap-multi-thread-overhead.cc $(OBJ) core/roaring.o -o $(OUTDIR)/$@ $(BLISS_LDFLAGS) $(LDFLAGS) $(CFLAGS)

test-bitmap-multi-thread-random: tests/test-bitmap-multi-thread-random.cc $(OBJ) core/roaring.o bliss
	$(CC) -g tests/test-bitmap-multi-thread-random.cc $(OBJ) core/roaring.o -o $(OUTDIR)/$@ $(BLISS_LDFLAGS) $(LDFLAGS) $(CFLAGS)

test-bitmap-multi-thread-random-1: tests/test-bitmap-multi-thread-random-1.cc $(OBJ) core/roaring.o bliss
	$(CC) -g tests/test-bitmap-multi-thread-random-1.cc $(OBJ) core/roaring.o -o $(OUTDIR)/$@ $(BLISS_LDFLAGS) $(LDFLAGS) $(CFLAGS)


bliss:
	make -C ./core/bliss-0.77

clean:
	make -C ./core/bliss-0.77 clean
	rm -f core/*.o bin/*
