<script lang="ts">
  import { ICONS, type IconName } from './paths';

  export let name: IconName;
  export let size = 16;
  export let label = '';
  let className = '';
  export { className as class };

  $: shape = ICONS[name];
</script>

<svg
  class={`banix-icon ${className}`}
  width={size}
  height={size}
  viewBox="0 0 24 24"
  fill="none"
  stroke="currentColor"
  stroke-width="1.6"
  stroke-linecap="round"
  stroke-linejoin="round"
  aria-hidden={label ? undefined : 'true'}
  aria-label={label || undefined}
  role={label ? 'img' : undefined}
>
  {#if shape.rects}
    {#each shape.rects as r}
      <rect x={r.x} y={r.y} width={r.width} height={r.height} rx={r.rx ?? 0} />
    {/each}
  {/if}
  {#if shape.circles}
    {#each shape.circles as c}
      <circle cx={c.cx} cy={c.cy} r={c.r} />
    {/each}
  {/if}
  {#each shape.paths as d}
    <path {d} />
  {/each}
</svg>

<style>
  .banix-icon {
    display: inline-block;
    vertical-align: middle;
    flex-shrink: 0;
  }
</style>
