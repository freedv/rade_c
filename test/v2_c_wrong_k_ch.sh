#!/bin/bash -x
#
# Run from a radae checkout (it uses radae's Python reference, models and build/src tools), see test/ctests.cmake
# RADE V2 wrong carrier detector, all C signal chain with a real valued (SSB radio like) channel:
# C transmitter (rade_tx_iq --v2) -> real int16 -> ch (freq offset, optional multipath, noise) ->
# C receiver (rade_rx_iq --v2, default AGC on). Independent of the Python channel simulation.
#
# usage: ~/rade_c/test/v2_c_wrong_k_ch.sh rade_c_build_src freq_offset_Hz expect [ch options]
#   expect: oor   out of range: PASS if no sync (n_acq 0) and mistune has the sign of freq_offset
#           in    in range: PASS if sync (n_acq >= 1), with no vetoes or in sync drops
#           wide  past +/-31 Hz but inside the wide range: PASS if the first whole carrier shift
#                 is in the direction of freq_offset, none was undone, and loss < 0.35
#   RX_OPTS (env): extra rade_rx_iq options, e.g. RX_OPTS=--no_wide_freq to test the veto alone
#   e.g. ~/rade_c/test/v2_c_wrong_k_ch.sh ~/rade_c/build/src -80 oor --mpp --fading_dir .
#
# scale 8192 + No -30 gives ~10 dB SNR3k with no clipping (see rade_c_v2_rx_eoo_mpp)

RADE_C=$1
f_off=$2
expect=$3
shift; shift; shift

build/src/lpcnet_demo -features wav/brian_g8sez.wav features_wk_ch.f32
cat features_wk_ch.f32 | ${RADE_C}/rade_tx_iq --v2 > tx_wk_ch.f32
cat tx_wk_ch.f32 | python3 f32toint16.py --real --scale 8192 > tx_wk_ch.raw
build/src/ch tx_wk_ch.raw rx_wk_ch.raw --No -30 --freq $f_off "$@"
python3 int16tof32.py --zeropad < rx_wk_ch.raw > rx_wk_ch.f32
cat rx_wk_ch.f32 | ${RADE_C}/rade_rx_iq --v2 -v 0 ${RX_OPTS} > features_rx_wk_ch.f32 2> rx_wk_ch.log
cat rx_wk_ch.log | grep "n_acq\|n_veto\|n_coarse"

n_acq=$(grep "n_acq:" rx_wk_ch.log | sed 's/n_acq: //')
n_veto=$(grep "n_veto:" rx_wk_ch.log | sed 's/.*n_veto: \([0-9]*\).*/\1/')
n_wk_drop=$(grep "n_wk_drop:" rx_wk_ch.log | sed 's/.*n_wk_drop: \([0-9]*\).*/\1/')
mistune=$(grep "mistune:" rx_wk_ch.log | sed 's/.*mistune: \(-*[0-9]*\).*/\1/')
f_sign=$(python3 -c "print(1 if $f_off > 0 else -1)")
n_shift_reject=$(grep "n_shift_reject:" rx_wk_ch.log | sed 's/.*n_shift_reject: \([0-9]*\).*/\1/')

pass=0
case $expect in
  oor)  [ "$n_acq" -eq 0 ] && [ "$mistune" -eq "$f_sign" ] && pass=1 ;;
  in)   [ "$n_acq" -ge 1 ] && [ "$n_veto" -eq 0 ] && [ "$n_wk_drop" -eq 0 ] && pass=1 ;;
  wide) # the over ends with an EOO, which takes the shift back to 0: check the shifts
        # made instead, from the verbose log of a second run
        cat rx_wk_ch.f32 | ${RADE_C}/rade_rx_iq --v2 -v 2 ${RX_OPTS} > /dev/null 2> rx_wk_ch_v.log
        k=$(grep "shifted by a whole carrier" rx_wk_ch_v.log | head -1 | sed 's/.*coarse_k=\(-*[0-9]*\).*/\1/')
        loss=$(python3 loss.py features_wk_ch.f32 features_rx_wk_ch.f32 --loss_test 0.35 --clip_start 300 | tail -1)
        echo "first shift: coarse_k=$k n_shift_reject: $n_shift_reject loss test: $loss"
        [ "$n_acq" -ge 1 ] && [ "$k" = "$f_sign" ] && [ "$n_shift_reject" -eq 0 ] && [ "$loss" = "PASS" ] && pass=1 ;;
esac
if [ $pass -eq 1 ]; then echo "PASS"; else echo "FAIL"; fi
