// 基础示例：读配方、改配方、合成事件。新配方见 ancient-bacteria.js。

sn2.log('kubejs ready; recipes=' + sn2.recipeCount() +
        ' items=' + sn2.itemNames().length);

// 改一个已有配方。
sn2.setTime('DA_CookedPneumoRecipe', 3.0);
sn2.setOutput('DA_CookedPneumoRecipe', 0, 4);
sn2.setName('DA_CookedPneumoRecipe', '熟肺鱼');

// 合成事件。
sn2.onCraftStart(function (recipe) {
  sn2.log('craft start: ' + recipe.name);
});
