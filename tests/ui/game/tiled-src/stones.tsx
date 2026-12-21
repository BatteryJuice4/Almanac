<?xml version="1.0" encoding="UTF-8"?>
<tileset version="1.10" tiledversion="1.12.2" name="stones" class="terrain" tilewidth="16" tileheight="16" tilecount="16" columns="8">
 <properties><property name="author" value="mktiled.py"/></properties>
 <image source="stones.png" width="128" height="32"/>
 <tile id="0"><properties><property name="solid" type="bool" value="true"/></properties></tile>
 <tile id="1" type="wall"><properties><property name="solid" type="bool" value="true"/><property name="hp" type="int" value="3"/></properties></tile>
 <tile id="2"><properties><property name="platform" type="bool" value="true"/></properties></tile>
 <tile id="3" type="water"><properties><property name="damage" type="int" value="1"/></properties><animation><frame tileid="3" duration="200"/><frame tileid="4" duration="200"/><frame tileid="5" duration="400"/></animation></tile>
 <tile id="6" type="gem"><properties><property name="worth" type="float" value="2.5"/><property name="name" value="spin"/></properties><animation><frame tileid="6" duration="150"/><frame tileid="7" duration="150"/></animation><objectgroup draworder="index" id="2"><object id="1" x="3" y="2" width="10" height="12"/></objectgroup></tile>
 <tile id="8"><properties><property name="text" value="This way"/></properties></tile>
 <tile id="10"><properties><property name="solid" type="bool" value="true"/></properties></tile>
 <wangsets><wangset name="Grass" type="edge" tile="10"><wangcolor name="grass" color="#ff28a03c" tile="10" probability="1"/><wangtile tileid="10" wangid="1,0,0,0,0,0,0,0"/><wangtile tileid="11" wangid="0,0,1,0,0,0,0,0"/><wangtile tileid="12" wangid="0,0,0,0,1,0,0,0"/><wangtile tileid="13" wangid="0,0,0,0,0,0,1,0"/></wangset></wangsets>
</tileset>
