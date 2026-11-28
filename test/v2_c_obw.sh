#!/bin/bash -x
#
# Run from a radae checkout (it uses radae's Python reference, models and build/src tools), see test/ctests.cmake
# RADE V2 C transmitter 99% power occupied bandwidth (OBW) matches the Python reference.
# Python reference: inference.sh --write_rx (FreeDV-060 Section 2.4 cmd line, no freq offset).
# C: rade_tx_wav --v2. Both measured with radae's obw.py (10 Hz RBW) on all.wav.
# PASS if the C OBW is within 5 Hz of the Python reference.
#
# usage: ~/rade_c/test/v2_c_obw.sh rade_c_build_src

RADE_C=$1

./inference.sh 250725/checkpoints/checkpoint_epoch_200.pth wav/all.wav /dev/null --rate_Fs --latent-dim 56 --peak \
  --cp 0.004 --time_offset -16 --correct_time_offset -16 --auxdata --w1_dec 128 --write_rx obw_py_rx.f32 --ssb_bpf
${RADE_C}/rade_tx_wav --v2 -v 0 wav/all.wav obw_c_tx.wav

py=$(python3 obw.py obw_py_rx.f32 | awk '{print $2}')
c=$(python3 obw.py obw_c_tx.wav | awk '{print $2}')
echo "OBW Python: $py Hz C: $c Hz"
if python3 -c "import sys; sys.exit(0 if abs(float('$c') - float('$py')) < 5.0 else 1)"; then
  echo PASS
else
  echo FAIL
fi
