// Example: SN2KubeJS P2/P3/P4 smoke test.
sn2.log('kubejs script loaded; recipes=' + sn2.recipeCount());

const before = sn2.recipes('DA_CookedPneumoRecipe');
if (before.length > 0) {
  sn2.setTime('DA_CookedPneumoRecipe', 3.0);
  sn2.setOutput('DA_CookedPneumoRecipe', 0, 4);
  sn2.log('edited: time=' + sn2.recipes('DA_CookedPneumoRecipe')[0].time);
}

var ticks = 0;
sn2.onTick(function () {
  if (++ticks === 3) sn2.log('tick callback works');
});

sn2.onCraftStart(function (recipe) {
  sn2.log('craft start: ' + recipe.name);
});
