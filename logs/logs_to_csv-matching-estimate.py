import re
import csv

def parse_log_file(input_path, output_path):
    # first pass: get datagraph name
    datagraph_name = None
    with open(input_path) as f:
        for L in f:
            if L.startswith('Command:'):
                parts = L.strip().split()
                datagraph_name = parts[2] if len(parts) >= 3 else None
                break
    if datagraph_name is None:
        raise RuntimeError('Could not find datagraph path.')

    steps = {}
    current_step = None
    current_batch = None

    with open(input_path) as f:
        for L in f:
            # detect new step
            m = re.search(r'========== Step\s+(\d+)\s+Starts', L)
            if m:
                current_step = int(m.group(1))
                steps[current_step] = {'batches': [], 'ratios': []}
                current_batch = None
                continue

            if current_step is None:
                continue

            # detect new batch
            if 'Batch' in L and 'match_upper_bound' in L:
                bid = int(re.search(r'Batch\s+(\d+):', L).group(1))
                current_batch = {'id': bid}
                steps[current_step]['batches'].append(current_batch)
                continue

            if not current_batch:
                continue

            # estimated matching memory
            if 'Estimated matching memory consumption with base:' in L:
                est = float(re.search(r'base:\s*([\d\.]+)\s*KB', L).group(1))
                current_batch['estimate'] = est
                continue

            # actual VmRSS
            if 'proc_mem after mtx global map update' in L and 'VmRSS' in L:
                rss = float(re.search(r'VmRSS:\s*([\d\.]+)\s*kB', L, re.I).group(1))
                current_batch['rss'] = rss
                current_batch['diff'] = abs(current_batch['estimate'] - rss)
                current_batch['ratio'] = (current_batch['estimate'] / rss
                                           if rss != 0 else None)
                steps[current_step]['ratios'].append(current_batch['ratio'])
                continue

            # candidate_pattern_mem_bytes
            if 'candidate_pattern_mem_bytes:' in L:
                current_batch['candidate_pattern_mem_bytes'] = float(
                    re.search(r'candidate_pattern_mem_bytes:\s*([\d\.]+)', L).group(1))
                continue

            # candidate_labeling_mem_bytes
            if 'candidate_labeling_mem_bytes:' in L:
                current_batch['candidate_labeling_mem_bytes'] = float(
                    re.search(r'candidate_labeling_mem_bytes:\s*([\d\.]+)', L).group(1))
                continue

            # MNI_map size
            if 'MNI_map size:' in L:
                current_batch['MNI_map_size'] = float(
                    re.search(r'MNI_map size:\s*([\d\.]+)', L).group(1))
                continue

            # mtx_global map size
            if 'mtx_global map size:' in L:
                current_batch['mtx_global_map_size'] = float(
                    re.search(r'mtx_global map size:\s*([\d\.]+)', L).group(1))
                continue

            # max_support
            if 'estimation value of max_support:' in L:
                ms = float(re.search(r'estimation value of max_support:\s*([\d\.]+)', L).group(1))
                current_batch['max_support'] = ms
                continue

    # write CSV
    headers = [
        'datagraph name',
        'Step',
        'Ratio: max_diff (matching batch estimate / matching batch VmRSS)',
        'Ratio: Avg (matching batch estimate / matching batch VmRSS)',
        'max_diff matching batch estimate',
        'max_diff matching batch VmRSS',
        'max_diff batch estimate candidate_pattern_mem_bytes',
        'max_diff batch actual candidate_labeling_mem_bytes',
        'max_diff batch estimate MNI_map size',
        'max_diff batch actual mtx_global map size',
        'max_support per step'
    ]

    with open(output_path, 'w', newline='') as out:
        writer = csv.writer(out)
        writer.writerow(headers)
        for step in sorted(steps):
            data = steps[step]
            # compute average ratio
            ratios = [r for r in data['ratios'] if r is not None]
            avg_ratio = sum(ratios) / len(ratios) if ratios else None

            print(f'Step {step} - Avg Ratio: {avg_ratio}')
            print(ratios)
            if step == 3:
                break;


            # find batch with largest diff
            max_b = max(data['batches'], key=lambda b: b.get('diff', 0))

            # find batch with second largest diff
            max_b = max(data['batches'], key=lambda b: b.get('diff', 0) if b != max_b else 0)

            # compute step-wide max_support
            supports = [b.get('max_support', 0) for b in data['batches']]
            step_max_support = max(supports) if supports else None

            writer.writerow([
                datagraph_name,
                f'Step {step}',
                max_b.get('ratio'),
                avg_ratio,
                max_b.get('estimate'),
                max_b.get('rss'),
                max_b.get('candidate_pattern_mem_bytes'),
                max_b.get('candidate_labeling_mem_bytes'),
                max_b.get('MNI_map_size'),
                max_b.get('mtx_global_map_size'),
                step_max_support
            ])



if __name__ == '__main__':
    # change these paths as needed
    INPUT_LOG = 'logs/fsm-multi-batched-OOC-fs_bin_fsm-multi-batched-OOC-fs_data_fb-3980_v_100_20_uni__3_0_16_100_5000_2025-05-20_14-04-38.log'
    OUTPUT_CSV = 'logs/metrics.csv'
    parse_log_file(INPUT_LOG, OUTPUT_CSV)
    print(f'Extraction complete. Results written to {OUTPUT_CSV}.')