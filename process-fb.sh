#!/bin/bash

# List of IDs and corresponding thresholds
IDS=(0 107 348 414 686 698 1684 1912 3437 3980)
thresholds=(200 700 140 110 80 30 500 500 300 30)

# Check if the user provided two arguments
if [ "$#" -ne 2 ]; then
    echo "Usage: $0 <size> <threads>"
    exit 1
fi

SIZE=$1
THREADS=$2

# Loop through each ID and corresponding threshold
for i in "${!IDS[@]}"; do
    ID=${IDS[$i]}
    THRESHOLD=${thresholds[$i]}
    bash run.sh bin/fsm-multi-abstract data/fb${ID}-normalized-multi/ $SIZE $THRESHOLD $THREADS
done