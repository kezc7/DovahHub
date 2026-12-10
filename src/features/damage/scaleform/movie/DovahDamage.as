// DovahDamage overlay, driven from the plugin.
import flash.filters.GlowFilter;

class DovahDamage extends MovieClip
{
    static var instance:DovahDamage;
    // game font, _sans shows up as boxes
    static var FONT:String = "$EverywhereBoldFont";
    var target:MovieClip;
    var fields:Object;
    var marker:MovieClip;
    var markerColor:Number;
    var readout:TextField;
    var readoutText:String;

    function DovahDamage()
    {
        target = MovieClip(_root);
        fields = new Object();
        stop();
    }

    static function main():Void
    {
        instance = new DovahDamage();
        MovieClip(_root).dovahDamage = instance;
    }

    // labelFont: one of the fonts DovahDamage.swfml embeds, for labels the game's font can't draw; empty for the game's.
    // top: the player's own number, drawn above everyone else's. Each slot has a depth of its own in one of two bands.
    function createNumber(id:Number, value:String, color:Number, label:String, labelFont:String, top:Boolean):Void
    {
        var key:String = String(id);
        var name:String = "DovahDamage_" + key;
        var field:TextField = fields[key];
        var depth:Number = (top ? 3000 : 1000) + id;
        // a text field can't change depth, so one in the other band is made again
        if (field != undefined && field.getDepth() != depth) {
            field.removeTextField();
            delete fields[key];
            field = undefined;
        }
        if (field == undefined) {
            target.createTextField(name, depth, 0, 0, 240, 60);
            field = TextField(target[name]);
            field.autoSize = "center";
            field.selectable = false;
            field.multiline = true;
            field.wordWrap = false;
            field.border = false;
            field.background = false;
            field.embedFonts = true;
            field.filters = [new GlowFilter(0x000000, 0.9, 3, 3, 6, 2, false, false)];
            fields[key] = field;
        }

        var format:TextFormat = new TextFormat(FONT, 22, color, false);
        format.align = "center";
        field.setNewTextFormat(format);
        var hasLabel:Boolean = label != undefined && label.length > 0;
        field.text = hasLabel ? value + "\n" + label : value;
        field.setTextFormat(format);
        if (hasLabel) {
            var useFont:String = labelFont != undefined && labelFont.length > 0 ? labelFont : FONT;
            var labelFormat:TextFormat = new TextFormat(useFont, 13, color, false);
            labelFormat.align = "center";
            field.setTextFormat(value.length + 1, field.text.length, labelFormat);
        }
        field.textColor = color;
        field._visible = false;
    }

    function updateNumber(id:Number, x:Number, y:Number, scale:Number, alpha:Number):Void
    {
        var field:TextField = fields[String(id)];
        if (field == undefined) return;
        // the plugin stacks a target's numbers itself
        field._xscale = scale * 100;
        field._yscale = scale * 100;
        field._x = x - field._width / 2;
        field._y = y - field._height / 2;
        field._alpha = alpha * 100;
        field._visible = alpha > 0;
    }

    function hideNumber(id:Number):Void
    {
        var field:TextField = fields[String(id)];
        if (field != undefined) field._visible = false;
    }

    function removeNumber(id:Number):Void
    {
        var key:String = String(id);
        var field:TextField = fields[key];
        if (field != undefined) {
            field.removeTextField();
            delete fields[key];
        }
    }

    function setHitMarker(x:Number, y:Number, color:Number, alpha:Number, scale:Number):Void
    {
        if (marker == undefined) {
            marker = target.createEmptyMovieClip("DovahHitMarker", 20000);
            marker.filters = [new GlowFilter(0x000000, 0.9, 3, 3, 5, 2, false, false)];
            markerColor = -1;
        }
        if (color != markerColor) {
            marker.clear();
            marker.lineStyle(2.5, color, 100, false, "normal", "round");
            var gap:Number = 6;
            var len:Number = 7;
            for (var sx:Number = -1; sx <= 1; sx += 2) {
                for (var sy:Number = -1; sy <= 1; sy += 2) {
                    marker.moveTo(sx * gap, sy * gap);
                    marker.lineTo(sx * (gap + len), sy * (gap + len));
                }
            }
            markerColor = color;
        }
        marker._x = x;
        marker._y = y;
        marker._xscale = scale * 100;
        marker._yscale = scale * 100;
        marker._alpha = alpha * 100;
        marker._visible = alpha > 0;
    }

    // DDA-45: the fight readout, right-aligned at (x, y): value and label ("38 DPS") over detail ("3410 / 1:42"). The
    // label's font is labelFont, as under a number; the text is only set again when it changes.
    function setReadout(value:String, label:String, labelFont:String, detail:String, x:Number, y:Number, alpha:Number):Void
    {
        if (readout == undefined) {
            target.createTextField("DovahDamage_Readout", 19000, 0, 0, 320, 80);
            readout = TextField(target["DovahDamage_Readout"]);
            readout.autoSize = "right";
            readout.selectable = false;
            readout.multiline = true;
            readout.wordWrap = false;
            readout.embedFonts = true;
            readout.filters = [new GlowFilter(0x000000, 0.9, 3, 3, 6, 2, false, false)];
            readoutText = "";
        }
        if (!(alpha > 0)) {
            readout._visible = false;
            return;
        }
        var head:String = value + " " + label;
        var text:String = head + "\n" + detail + "|" + labelFont;
        if (text != readoutText) {
            var format:TextFormat = new TextFormat(FONT, 30, 0xFFFFFF, false);
            format.align = "right";
            readout.setNewTextFormat(format);
            readout.text = head + "\n" + detail;
            readout.setTextFormat(format);
            var useFont:String = labelFont != undefined && labelFont.length > 0 ? labelFont : FONT;
            var labelFormat:TextFormat = new TextFormat(useFont, 30, 0xFFFFFF, false);
            labelFormat.align = "right";
            readout.setTextFormat(value.length + 1, head.length, labelFormat);
            var detailFormat:TextFormat = new TextFormat(FONT, 15, 0xE8E0CC, false);
            detailFormat.align = "right";
            readout.setTextFormat(head.length + 1, readout.text.length, detailFormat);
            readoutText = text;
        }
        readout._x = x - readout._width;
        readout._y = y;
        readout._alpha = alpha * 100;
        readout._visible = true;
    }

    // Self-test (DDA-14): each character of text in font, then U+E000, which no label font has, then
    // each character again in a font the movie doesn't have. One "width,x,y,w,h" per character, ';'
    // between them and '#' between the two runs; x,y,w,h are '-' without Scaleform's
    // getExactCharBoundaries. Drawn off screen in a field of its own; removeProbe takes it away.
    function probeGlyphs(font:String, text:String):String
    {
        var name:String = "DovahDamage_Probe";
        var field:TextField = TextField(target[name]);
        if (field == undefined) {
            target.createTextField(name, target.getNextHighestDepth(), -4000, -4000, 400, 60);
            field = TextField(target[name]);
            field.autoSize = "left";
            field.selectable = false;
            field.multiline = false;
            field.embedFonts = true;
        }
        var extensions = _global.gfxExtensions;
        _global.gfxExtensions = true;
        var inFont:String = measureEach(field, font, text + String.fromCharCode(0xE000));
        var noFont:String = measureEach(field, "DovahDamage NoSuchFont", text);
        _global.gfxExtensions = extensions;
        return inFont + "#" + noFont;
    }

    function measureEach(field:TextField, font:String, text:String):String
    {
        var format:TextFormat = new TextFormat(font, 22, 0xFFFFFF, false);
        var out:Array = new Array();
        for (var i:Number = 0; i < text.length; i++) {
            field.setNewTextFormat(format);
            field.text = text.charAt(i);
            field.setTextFormat(format);
            var box:String = "-,-,-,-";
            var exact:Function = field["getExactCharBoundaries"];
            if (exact != undefined) {
                var r:Object = exact.call(field, 0);
                if (r != undefined && r != null && !isNaN(r.x) && !isNaN(r.y) && !isNaN(r.width) && !isNaN(r.height)) {
                    box = r.x + "," + r.y + "," + r.width + "," + r.height;
                }
            }
            var width:Number = isNaN(field.textWidth) ? 0 : field.textWidth;
            out.push(width + "," + box);
        }
        return out.join(";");
    }

    function removeProbe():Void
    {
        var field:TextField = TextField(target["DovahDamage_Probe"]);
        if (field != undefined) field.removeTextField();
    }

    function reset():Void
    {
        if (readout != undefined) {
            readout.removeTextField();
            readout = undefined;
        }
        for (var key:String in fields) {
            var field:TextField = fields[key];
            if (field != undefined) field.removeTextField();
            delete fields[key];
        }
    }
}
