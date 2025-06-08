#!/bin/bash

# Check if logs directory exists, if not create it
mkdir -p logs

# Load the TBB environment variables
source tbb2020/bin/tbbvars.sh intel64

# Get the command input from the terminal
COMMAND="$@"

# Extract the base command name (for the log file)
BASE_COMMAND=$(basename "$1")

# Replace spaces and slashes in the command arguments with underscores for the log file name
ARGS=$(echo "$@" | sed 's/[ \/]/_/g')

# Generate the log file name based on the base command, arguments, and the current timestamp
LOG_FILE="logs/${BASE_COMMAND}_${ARGS}_$(date +'%Y-%m-%d_%H-%M-%S').log"

# Record the full command at the first line of the log file
echo "Command: $COMMAND" | tee -a "$LOG_FILE"

# Start the provided program in the background and redirect its output to the log file
$COMMAND > >(tee -a "$LOG_FILE") 2>&1 &

# Get the PID of the program
PID=$!

# In background: after 3 hours, check if the process is still alive; if so, log and kill it
(
  sleep 10800
  if kill -0 "$PID" 2>/dev/null; then
    echo "$(date +'%Y-%m-%d %H:%M:%S') Timeout of 3 hours reached. Killing process $PID." | tee -a "$LOG_FILE"
    kill -TERM "$PID"
  fi
) &

# Wait for the program (or for it to be terminated by the timeout)
wait "$PID"
