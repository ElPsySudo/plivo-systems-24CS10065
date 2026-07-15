#!/bin/bash

run_tests() {
    local profile=$1
    local delay=$2
    local num_runs=$3
    echo "======================================"
    echo "Testing Profile $profile with delay $delay ms ($num_runs runs)"
    echo "======================================"
    for i in $(seq 1 $num_runs); do
        echo -n "Run $i (seed $i): "
        # Run and extract the SCORE section
        output=$(python3 run.py --sender_cmd ../sender --receiver_cmd ../receiver --profile $profile --delay_ms $delay --seed $i 2>&1)
        
        misses=$(echo "$output" | grep "deadline misses" | awk '{print $4, $5}')
        result=$(echo "$output" | grep "RESULT" | awk '{print $3}')
        overhead=$(echo "$output" | grep "bandwidth overhead" | awk '{print $4}')
        
        if [ -z "$result" ]; then
            echo "FAILED (Crashed or no score)"
            # echo "$output"
        else
            echo "Result: $result | Misses: $misses | Overhead: $overhead"
        fi
    done
}

cd systems_handout

# Tune Profile A
run_tests "profiles/A.json" 100 5
run_tests "profiles/A.json" 120 5

# Tune Profile B
run_tests "profiles/B.json" 120 5
run_tests "profiles/B.json" 160 5
