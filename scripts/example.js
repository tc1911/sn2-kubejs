// Example: SN2KubeJS P2 smoke test.
sn2.log('kubejs script loaded; recipes=' + sn2.recipeCount());

const before = sn2.recipes('DA_CookedPneumoRecipe');
if (before.length > 0) {
  sn2.log('before: ' + before[0].name + ' time=' + before[0].time +
          ' out=' + before[0].outputs.length);
  const ok = sn2.setTime('DA_CookedPneumoRecipe', 3.0);
  const after = sn2.recipes('DA_CookedPneumoRecipe');
  sn2.log('setTime=' + ok + ' time now=' + after[0].time);

  const outOk = sn2.setOutput('DA_CookedPneumoRecipe', 0, 4);
  sn2.log('setOutput=' + outOk + ' count now=' + sn2.recipes('DA_CookedPneumoRecipe')[0].outputs[0].count);
}
