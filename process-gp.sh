#!/bin/bash

# Declare the array of IDs
IDS=(
    # 105646458226420473639
    # 103752943025677384806
    # 107489144252174167638
    # 113718775944980638561
    107362628080904735459
    109130886479781915270
    103236949470535942612
    102340116189726655233
    109213135085178239952
    101185748996927059931
    112573107772208475213
)

thresholds=(
    # 2000
    # 2000
    # 1000
    # 1000
    800
    700
    700
    500
    500
    300
    300
)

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
    bash run.sh bin/fsm-multi-abstract data/selected-multi/gp${ID}_normalized/ $SIZE $THRESHOLD $THREADS
done
