// 远古细菌：把游戏里能拿到的每一种 Resource 材料各消耗 1 个，合成 1 个远古细菌。

var items = sn2.itemNames();
var requirements = [];
for (var i = 0; i < items.length; i++) {
  var item = items[i];
  if (item.indexOf('/ItemType/Resource/') < 0) {
    continue;
  }
  if (item.indexOf('KeyItem') >= 0) {
    continue;  // 任务钥匙类物品不算材料
  }
  if (item.indexOf('AxumBioprintCulture') >= 0) {
    continue;  // 不要把自己算成材料
  }
  requirements.push({ item: item, count: 1 });
}
sn2.log('ancient bacteria: ' + requirements.length + ' resource ingredients');

sn2.addRecipe({
  name: 'KubeJS_AncientBacteria',
  displayName: '远古细菌',
  template: 'DA_CookedPneumoRecipe',
  time: 60,
  outputs: [{ item: 'DA_AxumBioprintCulture_ItemType', count: 1 }],
  requirements: requirements
});

sn2.log('ancient recipe: ' + JSON.stringify(sn2.getRecipe('KubeJS_AncientBacteria')));
