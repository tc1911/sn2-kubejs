// Full demo: read, edit, add, remove and craft events.
sn2.log('kubejs ready; recipes=' + sn2.recipeCount());

sn2.setTime('DA_CookedPneumoRecipe', 3.0);
sn2.setOutput('DA_CookedPneumoRecipe', 0, 4);
sn2.log('edited: time=' + sn2.recipes('DA_CookedPneumoRecipe')[0].time +
        ' out=' + sn2.recipes('DA_CookedPneumoRecipe')[0].outputs[0].count);

const before = sn2.recipeCount();
sn2.removeRecipe('DA_CookedSeaOliveRecipe');
sn2.addRecipe('DA_CookedPneumoRecipe', 'KubeJS_TestRecipe');
sn2.log('count: ' + before + ' -> ' + sn2.recipeCount() +
        ' clone=' + sn2.recipes('KubeJS_TestRecipe').length);

sn2.onCraftStart(function (recipe) {
  sn2.log('craft start: ' + recipe.name);
});
