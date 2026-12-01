<script lang="ts">
  import { dbToMeterPct, linearToDb } from '../lib/ipc';

  export let peak = 0;
  export let rms = 0;
  export let orientation: 'vertical' | 'horizontal' = 'vertical';

  $: peakDb = linearToDb(peak);
  $: rmsDb = linearToDb(rms);
  $: peakPct = dbToMeterPct(peakDb);
  $: rmsPct = dbToMeterPct(rmsDb);
  $: clipping = peak >= 0.98;
</script>

<div
  class="vu-meter"
  class:horizontal={orientation === 'horizontal'}
  aria-label="VU Meter"
  data-peak-db={peakDb.toFixed(1)}
>
  <div class="track">
    <div
      class="rms-bar"
      style={orientation === 'vertical' ? `height: ${rmsPct}%` : `width: ${rmsPct}%`}
    ></div>
    <div
      class="peak-bar"
      class:clip={clipping}
      style={orientation === 'vertical' ? `height: ${peakPct}%` : `width: ${peakPct}%`}
    ></div>
  </div>
</div>

<style>
  .vu-meter {
    display: flex;
    align-items: stretch;
    width: 12px;
    height: 112px;
  }
  .vu-meter.horizontal {
    width: 100%;
    height: 10px;
  }
  .track {
    position: relative;
    width: 100%;
    height: 100%;
    background: #0b0d11;
    border: 1px solid #232832;
    border-radius: 3px;
    overflow: hidden;
  }
  .peak-bar,
  .rms-bar {
    position: absolute;
    left: 0;
    bottom: 0;
    width: 100%;
    transition: height 33ms linear, width 33ms linear;
  }
  .horizontal .peak-bar,
  .horizontal .rms-bar {
    top: 0;
    height: 100%;
  }
  .peak-bar {
    background: linear-gradient(to top, #22c55e 0%, #22c55e 75%, #f59e0b 90%, #ef4444 100%);
    opacity: 0.35;
  }
  .horizontal .peak-bar {
    background: linear-gradient(to right, #22c55e 0%, #22c55e 75%, #f59e0b 90%, #ef4444 100%);
  }
  .rms-bar {
    background: #22c55e;
    opacity: 0.9;
  }
  .peak-bar.clip {
    background: #ef4444;
    opacity: 0.95;
  }
</style>
