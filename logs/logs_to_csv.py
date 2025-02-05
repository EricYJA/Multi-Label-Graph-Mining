#!/usr/bin/env python3
import re
import csv
import sys
import os

def parse_log(file_path):
    steps_data = {}
    current_step = None
    # Look for a new step with a line like "========== Step X Starts =========="
    step_start_pattern = re.compile(r"=+\s*Step\s+(\d+)\s+Starts\s*=+")
    
    patterns = {
        'total_unlabeled_match_count': re.compile(r"total_unlabeled_match_count:\s*(\d+)"),
        'total_match_count': re.compile(r"total_match_count:\s*(\d+)"),
        'valid_match_count': re.compile(r"valid_match_count:\s*(\d+)"),
        'frequent_MNI_count': re.compile(r"(?:Step\s+\d+\s+)?frequent_MNI_count:\s*(\d+)"),
        'global_MNI_count': re.compile(r"(?:Step\s+\d+\s+)?global_MNI_count:\s*(\d+)"),
        'local_max_MNI_count': re.compile(r"local_max_MNI_count:\s*(\d+)"),
        'local_max_MNI_size': re.compile(r"local_max_MNI_size:\s*([\d\.]+)\s*[kK][bB]"),
        'agg_mem_size': re.compile(r"agg_mem_size:\s*([\d\.]+)\s*[kK][bB]"),
        'matching - VmRSS': re.compile(r"matching\s*-\s*VmRSS:\s*(\d+)\s*[kK][bB]"),
        'Approximate Params memory usage': re.compile(r"Approximate Params memory usage:\s*(\d+)\s*[kK][bB]"),
        'global_params - VmRSS': re.compile(r"global_params\s*-\s*VmRSS:\s*(\d+)\s*[kK][bB]")
    }
    
    with open(file_path, 'r') as file:
        for line in file:
            step_match = step_start_pattern.search(line)
            if step_match:
                step_number = step_match.group(1)
                current_step = "Step " + step_number
                steps_data[current_step] = {}
                continue
            if current_step is None:
                continue
            for key, pattern in patterns.items():
                match = pattern.search(line)
                if match:
                    steps_data[current_step][key] = match.group(1)
    return steps_data

def write_csv(steps_data, output_csv):
    headers = ['total_unlabeled_match_count', 'total_match_count', 'valid_match_count',
               'frequent_MNI_count', 'global_MNI_count', 'local_max_MNI_count',
               'local_max_MNI_size', 'agg_mem_size', 'matching - VmRSS',
               'Approximate Params memory usage', 'global_params - VmRSS']
    with open(output_csv, 'w', newline='') as csvfile:
        writer = csv.writer(csvfile)
        writer.writerow(["Step"] + headers)
        for step in sorted(steps_data.keys(), key=lambda s: int(s.split()[1])):
            row = [step] + [steps_data[step].get(header, "") for header in headers]
            writer.writerow(row)

if __name__ == "__main__":
    if len(sys.argv) != 2:
        print("Usage: python parse_log.py input_log_file")
        sys.exit(1)
    input_file = sys.argv[1]
    base, ext = os.path.splitext(input_file)
    output_file = base + ".csv"
    data = parse_log(input_file)
    write_csv(data, output_file)
    print("CSV file created:", output_file)
