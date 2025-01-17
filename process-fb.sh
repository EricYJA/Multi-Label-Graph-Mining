#!/bin/bash

# List of IDs
IDS=(0 107 348 414 686 698 1684 1912 3437 3980)

# Check if the user provided three arguments
if [ "$#" -ne 3 ]; then
    echo "Usage: $0 <size> <threshold> <threads>"
    exit 1
fi

SIZE=$1
THRESHOLD=$2
THREADS=$3

# Loop through each ID and run the command
for ID in "${IDS[@]}"; do
    bash run.sh bin/fsm-multi-abstract data/fb${ID}-normalized-multi/ $SIZE $THRESHOLD $THREADS
done
