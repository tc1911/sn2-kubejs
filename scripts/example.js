// Full demo: read, edit, define new recipes, craft events.

sn2.log('kubejs ready; recipes=' + sn2.recipeCount() +
        ' items=' + sn2.itemNames().length);
const items = sn2.itemNames();
if (items.length > 0) {
  sn2.log('item sample: ' + items.slice(0, 5).join(', '));
}

// 1. Edit an existing recipe.
sn2.setTime('DA_CookedPneumoRecipe', 3.0);
sn2.setOutput('DA_CookedPneumoRecipe', 0, 4);
sn2.setName('DA_CookedPneumoRecipe', '熟肺鱼');
sn2.log('edited: ' + JSON.stringify(sn2.getRecipe('DA_CookedPneumoRecipe')));

// 2. Define a new recipe from a structured spec (outputs/requirements are
//    optional; omitted fields are inherited from the template).
sn2.addRecipe({
  name: 'KubeJS_PneumoStew',
  displayName: 'KubeJS 炖肺鱼',
  template: 'DA_CookedPneumoRecipe',
  time: 5,
  requirements: [{ item: 'DA_TarGraphene_ItemType', count: 2 }]
});
if (items.length > 0) {
  sn2.log('addOutput -> ' + sn2.addOutput('KubeJS_PneumoStew', items[0], 1));
}

// 3. Remove a recipe from the registry.
sn2.removeRecipe('DA_CookedSeaOliveRecipe');
const stew = sn2.recipes('KubeJS_PneumoStew')[0];
sn2.log('new recipe: ' + JSON.stringify(stew));
sn2.log('count now: ' + sn2.recipeCount());

// 4. Craft events.
sn2.onCraftStart(function (recipe) {
  sn2.log('craft start: ' + recipe.name);
});
