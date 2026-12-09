// Example: SN2KubeJS P2/P3 smoke test.
sn2.log('kubejs script loaded; recipes=' + sn2.recipeCount());

const before = sn2.recipes('DA_CookedPneumoRecipe');
if (before.length > 0) {
  sn2.log('before: time=' + before[0].time + ' out=' + before[0].outputs[0].count);
  sn2.setTime('DA_CookedPneumoRecipe', 3.0);
  sn2.setOutput('DA_CookedPneumoRecipe', 0, 4);
  const after = sn2.recipes('DA_CookedPneumoRecipe');
  sn2.log('after: time=' + after[0].time + ' out=' + after[0].outputs[0].count);
}

const countBefore = sn2.recipeCount();
sn2.removeRecipe('DA_CookedSeaOliveRecipe');
const countAfter = sn2.recipeCount();
sn2.log('remove recipe: ' + countBefore + ' -> ' + countAfter);

const addBefore = sn2.recipeCount();
sn2.addRecipe('DA_CookedPneumoRecipe', 'KubeJS_TestRecipe');
const addAfter = sn2.recipeCount();
sn2.log('add recipe: ' + addBefore + ' -> ' + addAfter +
        ' matches=' + sn2.recipes('KubeJS_TestRecipe').length);
