package nx.macro;

#if macro
import haxe.macro.Context;
import haxe.macro.Expr;
import haxe.macro.ExprTools;
import haxe.macro.Type;

/**
 * Build-time patches applied to library classes on Switch, versioned in this repo instead of editing the
 * unpinned local library copies. Each patch matches the exact stock code and fails the build if it does not
 * find it exactly once, so a library update can never silently drop or misapply it.
 *
 * Registered from project.hxp (configureCustomMacros) with addMetadata('@:build(...)', '<library class>').
 */
class NXLibraryPatches
{
  /**
   * lime.graphics.Image: route the two decode calls through nx.NXImageDecode (single-copy decode, INC-49).
   * Disable with -Dnx_legacy_image_decode for A/B tests.
   */
  public static function singleCopyImageDecode():Array<Field>
  {
    if (!Context.defined('switch') || Context.defined('nx_legacy_image_decode')) return null;
    var fields:Array<Field> = Context.getBuildFields();
    var found:Map<String, Int> = ['__fromFile' => 0, '__fromBytes' => 0];
    for (field in fields)
    {
      if (!found.exists(field.name)) continue;
      switch (field.kind)
      {
        case FFun(f) if (f.expr != null):
          f.expr = rewriteDecodeCalls(f.expr, field.name, found);
        default:
      }
    }
    for (name => count in found)
    {
      if (count != 1)
      {
        Context.fatalError('NXLibraryPatches: expected exactly one stock NativeCFFI.lime_image_load_* call with an empty ImageBuffer in lime.graphics.Image.$name, found $count. Update the patch for this lime version.',
          Context.currentPos());
      }
    }
    // Marker checked by requirePatched(): proves the patch really ran in this compilation.
    Context.getLocalClass().get().meta.add(':nxPatched', [], Context.currentPos());
    return fields;
  }

  /**
   * The only native upload in openfl.display3D.textures.TextureBase.__uploadFromImage (TextureBase.hx:428). The html5
   * branches around it are already removed by the parser when build macros run.
   */
  static final STOCK_IMAGE_UPLOAD_ARGS:Array<String> = [
    'gl.TEXTURE_2D', '0', 'internalFormat', 'image.buffer.width', 'image.buffer.height', '0', 'format', 'gl.UNSIGNED_BYTE', 'image.data'
  ];

  /**
   * openfl.display3D.textures.TextureBase: route the single full-image glTexImage2D of __uploadFromImage through
   * nx.NXTextureUpload (row-band uploads, INC-49). Disable with -Dnx_legacy_texture_upload for A/B tests.
   */
  public static function bandedTextureUpload():Array<Field>
  {
    if (!Context.defined('switch') || Context.defined('nx_legacy_texture_upload')) return null;
    var fields:Array<Field> = Context.getBuildFields();
    var count:Array<Int> = [0];
    for (field in fields)
    {
      if (field.name != '__uploadFromImage') continue;
      switch (field.kind)
      {
        case FFun(f) if (f.expr != null):
          f.expr = rewriteImageUpload(f.expr, count);
        default:
      }
    }
    if (count[0] != 1)
    {
      Context.fatalError('NXLibraryPatches: expected exactly one stock gl.texImage2D(${STOCK_IMAGE_UPLOAD_ARGS.join(", ")}) in openfl.display3D.textures.TextureBase.__uploadFromImage, found ${count[0]}. Update the patch for this OpenFL version.',
        Context.currentPos());
    }
    Context.getLocalClass().get().meta.add(':nxBanded', [], Context.currentPos());
    return fields;
  }

  /**
   * openfl.display3D.textures.TextureBase: drop the GL_TEXTURE_LOD_BIAS call from __setSamplerState. The Switch context
   * is OpenGL ES, where that texture parameter does not exist: every sampler state change raised GL_INVALID_ENUM (the
   * 0x500 seen every frame), which also hid real GL errors from the upload checks. OpenFL never sets a bias other than
   * 0, so nothing changes on screen. Disable with -Dnx_stock_lod_bias for A/B tests.
   */
  public static function glesSamplerState():Array<Field>
  {
    if (!Context.defined('switch') || Context.defined('nx_stock_lod_bias')) return null;
    var fields:Array<Field> = Context.getBuildFields();
    var count:Array<Int> = [0];
    for (field in fields)
    {
      if (field.name != '__setSamplerState') continue;
      switch (field.kind)
      {
        case FFun(f) if (f.expr != null):
          f.expr = removeLodBias(f.expr, count);
        default:
      }
    }
    if (count[0] != 1)
    {
      Context.fatalError('NXLibraryPatches: expected exactly one stock gl.texParameterf(__textureTarget, 34049, state.lodBias) in openfl.display3D.textures.TextureBase.__setSamplerState, found ${count[0]}. Update the patch for this OpenFL version.',
        Context.currentPos());
    }
    Context.getLocalClass().get().meta.add(':nxNoLodBias', [], Context.currentPos());
    return fields;
  }

  /**
   * polymod.hscript._internal.Interp (the HScript interpreter that runs every mod and game script): `return`,
   * `break` and `continue` without exceptions (INC-74).
   *
   * Stock hscript implements them by throwing an enum (`throw SReturn`), caught at the function boundary
   * (`exprReturn`), and wraps every loop iteration in a closure and a try/catch (`loopRun(() -> expr(e))`). On hxcpp a
   * thrown exception unwinds through C++ frames, which costs a lot on the Switch CPU: vs. Sonic.exe spent 25-35 ms
   * per frame inside the scripts at 1020 MHz. Here they set `nxStop` (1 break, 2 continue, 3 return) and return
   * null; a block stops at the first expression that set it, a loop clears break/continue and passes a return up,
   * and exprReturn clears it and hands back `returnValue`. Same results as stock: the value of a function without a
   * return is still its last expression, and a break or continue outside a loop still fails ("Invalid break").
   * Disable with -Dnx_hscript_exceptions for A/B tests.
   */
  public static function hscriptControlFlow():Array<Field>
  {
    if (!Context.defined('switch') || Context.defined('nx_hscript_exceptions')) return null;
    var fields:Array<Field> = Context.getBuildFields();
    var pos = Context.currentPos();
    fields.push({name: 'nxStop', access: [], kind: FVar(macro :Int, macro 0), pos: pos});

    var bodies:Map<String, Expr> = [
      'exprReturn' => macro {
        var v:Dynamic = expr(e);
        var stop:Int = nxStop;
        nxStop = 0;
        if (stop == 3)
        {
          v = returnValue;
          returnValue = null;
        }
        else if (stop == 1) throw "Invalid break";
        else if (stop == 2) throw "Invalid continue";
        return v;
      },
      'whileLoop' => macro {
        var old = declared.length;
        while (expr(econd) == true)
        {
          expr(e);
          if (nxStop != 0)
          {
            if (nxStop == 2) nxStop = 0;
            else
            {
              if (nxStop == 1) nxStop = 0;
              break;
            }
          }
        }
        restore(old);
      },
      'doWhileLoop' => macro {
        var old = declared.length;
        do
        {
          expr(e);
          if (nxStop != 0)
          {
            if (nxStop == 2) nxStop = 0;
            else
            {
              if (nxStop == 1) nxStop = 0;
              break;
            }
          }
        }
        while (expr(econd) == true);
        restore(old);
      },
      'forLoop' => macro {
        var old = declared.length;
        declared.push({n: n, old: locals.get(n)});
        var it = makeIterator(expr(it));
        while (it.hasNext())
        {
          locals.set(n, {r: it.next()});
          expr(e);
          if (nxStop != 0)
          {
            if (nxStop == 2) nxStop = 0;
            else
            {
              if (nxStop == 1) nxStop = 0;
              break;
            }
          }
        }
        restore(old);
      },
      'forKeyValueLoop' => macro {
        var old = declared.length;
        declared.push({n: vk, old: locals.get(vk)});
        declared.push({n: vv, old: locals.get(vv)});
        var it = makeKeyValueIterator(expr(it));
        while (it.hasNext())
        {
          var v = it.next();
          locals.set(vk, {r: v.key});
          locals.set(vv, {r: v.value});
          expr(e);
          if (nxStop != 0)
          {
            if (nxStop == 2) nxStop = 0;
            else
            {
              if (nxStop == 1) nxStop = 0;
              break;
            }
          }
        }
        restore(old);
      },
    ];
    // The stock bodies these replace: they must still be the throwing versions.
    var stockMarks:Map<String, String> = [
      'exprReturn' => 'SReturn',
      'whileLoop' => 'loopRun',
      'doWhileLoop' => 'loopRun',
      'forLoop' => 'loopRun',
      'forKeyValueLoop' => 'loopRun',
    ];
    var replaced:Map<String, Bool> = [];
    var caseCount:Map<String, Int> = ['EBlock' => 0, 'EBreak' => 0, 'EContinue' => 0, 'EReturn' => 0];
    for (field in fields)
    {
      switch (field.kind)
      {
        case FFun(f) if (f.expr != null):
          if (bodies.exists(field.name))
          {
            if (ExprTools.toString(f.expr).indexOf(stockMarks.get(field.name)) == -1)
              Context.fatalError('NXLibraryPatches: polymod Interp.${field.name} no longer has its stock ${stockMarks.get(field.name)}. Update hscriptControlFlow for this polymod version.', pos);
            f.expr = bodies.get(field.name);
            replaced.set(field.name, true);
          }
          else if (field.name == 'expr')
          {
            f.expr = rewriteHscriptCases(f.expr, caseCount);
          }
        default:
      }
    }
    for (name in bodies.keys())
      if (!replaced.exists(name)) Context.fatalError('NXLibraryPatches: polymod Interp.$name not found. Update hscriptControlFlow for this polymod version.', pos);
    for (name => count in caseCount)
      if (count != 1) Context.fatalError('NXLibraryPatches: expected exactly one stock case $name in polymod Interp.expr, found $count. Update hscriptControlFlow for this polymod version.', pos);
    Context.getLocalClass().get().meta.add(':nxHscriptFlow', [], pos);
    return fields;
  }

  /**
   * polymod.hscript._internal.PolymodScriptClass.findVar: remember the names that are not variables of the script
   * (INC-74). Interp asks findVar for every identifier a scripted class reads or writes (locals, imports such as
   * FlxG or Math, functions), to see whether it is a property with a getter or setter. buildCaches already put every
   * variable of the class in _cachedVarDecls, so for any other name the stock fallback loops over all the fields of
   * the script, comparing names, and finds nothing, again on every access. Here a name that the loop did not find is
   * remembered per instance and answered at once next time. The class fields never change after parsing, so the
   * results are the same. Disable with -Dnx_hscript_findvar_scan.
   */
  public static function hscriptVarMisses():Array<Field>
  {
    if (!Context.defined('switch') || Context.defined('nx_hscript_findvar_scan')) return null;
    var fields:Array<Field> = Context.getBuildFields();
    var pos = Context.currentPos();
    var found:Int = 0;
    for (field in fields)
    {
      if (field.name != 'findVar') continue;
      switch (field.kind)
      {
        case FFun(f) if (f.expr != null):
          var stock:String = ExprTools.toString(f.expr);
          for (mark in ['_cachedVarDecls.exists(name)', 'if (cacheOnly) return null', 'for (f in _c.fields)', 'case KVar(v)', 'AStatic'])
            if (stock.indexOf(mark) == -1)
              Context.fatalError('NXLibraryPatches: polymod PolymodScriptClass.findVar changed ("$mark" missing). Update hscriptVarMisses for this polymod version.', pos);
          f.expr = macro {
            if (_cachedVarDecls != null && _cachedVarDecls.exists(name)) return _cachedVarDecls.get(name);
            if (cacheOnly) return null;
            if (nxVarMisses.exists(name)) return null;
            for (f in _c.fields)
            {
              if (f.name == name)
              {
                switch (f.kind)
                {
                  case KVar(v):
                    if (excludeStatic && f.access.contains(AStatic)) return null;
                    _cachedVarDecls?.set(name, v);
                    return v;
                  case _:
                }
              }
            }
            nxVarMisses.set(name, true);
            return null;
          };
          found++;
        default:
      }
    }
    if (found != 1) Context.fatalError('NXLibraryPatches: polymod PolymodScriptClass.findVar not found. Update hscriptVarMisses.', pos);
    fields.push({name: 'nxVarMisses', access: [APrivate], kind: FVar(macro :Map<String, Bool>, macro new Map<String, Bool>()), pos: pos});
    return fields;
  }

  // What each stock case of Interp.expr must contain (the throwing versions this patch replaces).
  static final STOCK_HSCRIPT_CASES:Map<String, Array<String>> = [
    'EBlock' => ['for (e in exprs)', 'restore(old)', 'return v'],
    'EBreak' => ['throw SBreak'],
    'EContinue' => ['throw SContinue'],
    'EReturn' => ['returnValue = ', 'throw SReturn'],
  ];

  static function rewriteHscriptCases(e:Expr, count:Map<String, Int>):Expr
  {
    switch (e.expr)
    {
      case ESwitch(subject, cases, def):
        for (c in cases)
        {
          if (c.values.length != 1) continue;
          var name:String = switch (c.values[0].expr)
          {
            case EConst(CIdent(n)): n;
            case ECall({expr: EConst(CIdent(n))}, _): n;
            default: null;
          };
          if (name == null || !STOCK_HSCRIPT_CASES.exists(name) || c.expr == null) continue;
          var stock:String = ExprTools.toString(c.expr);
          var isStock:Bool = true;
          for (mark in STOCK_HSCRIPT_CASES.get(name))
            if (stock.indexOf(mark) == -1) isStock = false;
          if (!isStock) continue;
          count.set(name, count.get(name) + 1);
          c.expr = switch (name)
          {
            case 'EBlock': macro {
                var old = declared.length;
                var v = null;
                for (e in exprs)
                {
                  v = expr(e);
                  if (nxStop != 0) break;
                }
                restore(old);
                return v;
              };
            case 'EBreak': macro {
                nxStop = 1;
                return null;
              };
            case 'EContinue': macro {
                nxStop = 2;
                return null;
              };
            default: macro {
                returnValue = e == null ? null : expr(e);
                nxStop = 3;
                return null;
              };
          };
        }
        return {expr: ESwitch(rewriteHscriptCases(subject, count), cases, def), pos: e.pos};
      default:
        return ExprTools.map(e, (sub) -> rewriteHscriptCases(sub, count));
    }
  }

  static function removeLodBias(e:Expr, count:Array<Int>):Expr
  {
    return switch (e.expr)
    {
      case ECall({expr: EField({expr: EConst(CIdent('gl'))}, 'texParameterf', _)}, args)
        if (args.length == 3 && ExprTools.toString(args[0]) == '__textureTarget' && ExprTools.toString(args[1]) == '34049'
          && ExprTools.toString(args[2]) == 'state.lodBias'):
        count[0]++;
        var replacement:Expr = macro {};
        replacement.pos = e.pos;
        replacement;
      default:
        ExprTools.map(e, (sub) -> removeLodBias(sub, count));
    };
  }

  static function rewriteImageUpload(e:Expr, count:Array<Int>):Expr
  {
    return switch (e.expr)
    {
      case ECall({expr: EField({expr: EConst(CIdent('gl'))}, 'texImage2D', _)}, args) if (isStockImageUpload(args)):
        count[0]++;
        var replacement:Expr = macro nx.NXTextureUpload.upload(this, gl, internalFormat, format, image);
        replacement.pos = e.pos;
        replacement;
      default:
        ExprTools.map(e, (sub) -> rewriteImageUpload(sub, count));
    };
  }

  static function isStockImageUpload(args:Array<Expr>):Bool
  {
    if (args.length != STOCK_IMAGE_UPLOAD_ARGS.length) return false;
    for (i in 0...args.length)
    {
      if (ExprTools.toString(args[i]) != STOCK_IMAGE_UPLOAD_ARGS[i]) return false;
    }
    return true;
  }

  /**
   * Build guard registered from nx.NXMain (always compiled on Switch): fails the build if lime.graphics.Image or
   * openfl.display3D.textures.TextureBase was typed without its patch (class renamed or moved by a library update, or
   * typed before the metadata from project.hxp was registered), so no stock path can come back silently. Each
   * check is skipped only by its own flag (-Dnx_legacy_image_decode, -Dnx_legacy_texture_upload, -Dnx_stock_lod_bias).
   */
  public static function requirePatched():Array<Field>
  {
    if (!Context.defined('switch') || Context.defined('display')) return null;
    var checkDecode:Bool = !Context.defined('nx_legacy_image_decode');
    var checkUpload:Bool = !Context.defined('nx_legacy_texture_upload');
    var checkLodBias:Bool = !Context.defined('nx_stock_lod_bias');
    var checkMask:Bool = !Context.defined('nx_stock_mask_shader');
    if (!checkDecode && !checkUpload && !checkLodBias && !checkMask) return null;
    // onGenerate runs once with every type that will be generated (onAfterTyping can be called again with only the
    // types added by other macros, which does not include lime.graphics.Image).
    Context.onGenerate(function(types) {
      var found:Bool = false;
      var patched:Bool = false;
      var textureFound:Bool = false;
      var texturePatched:Bool = false;
      var lodBiasPatched:Bool = false;
      var maskShaders:Map<String, Bool> = ['openfl.display._internal.Context3DMaskShader' => false, 'openfl.display._internal.Context3DAlphaMaskShader' => false];
      for (type in types)
      {
        switch (type)
        {
          case TInst(ref, _):
            var cls = ref.get();
            var path:String = cls.pack.join('.') + '.' + cls.name;
            if (path == 'lime.graphics.Image')
            {
              found = true;
              patched = cls.meta.has(':nxPatched');
            }
            else if (maskShaders.exists(path))
            {
              // Patched = the header from project.hxp is there and the stock sources still expand #pragma header.
              // OpenFL keeps the shader metadata on the constructor.
              var ctor = cls.constructor != null ? cls.constructor.get() : null;
              var pragma:Bool = false;
              if (ctor != null)
                for (entry in ctor.meta.get())
                  if (entry.name == ':glVertexSource' && entry.params.length == 1)
                    pragma = Std.string(ExprTools.getValue(entry.params[0])).indexOf('#pragma header') != -1;
              var headers:Bool = ctor != null && ctor.meta.has(':glVertexHeader') && ctor.meta.has(':glFragmentHeader');
              if (headers && !pragma)
                Context.fatalError('NXLibraryPatches: $path no longer uses #pragma header in its vertex source; the mask header patch (project.hxp) would declare everything twice. Remove it.', Context.currentPos());
              maskShaders.set(path, headers && pragma);
            }
            else if (path == 'openfl.display3D.textures.TextureBase')
            {
              textureFound = true;
              texturePatched = cls.meta.has(':nxBanded');
              lodBiasPatched = cls.meta.has(':nxNoLodBias');
            }
          default:
        }
      }
      if (checkDecode && (!found || !patched))
      {
        Context.fatalError('NXLibraryPatches: lime.graphics.Image was ${found ? "typed without the single-copy decode patch" : "not found"}. Check configureCustomMacros in project.hxp.',
          Context.currentPos());
      }
      if (checkUpload && (!textureFound || !texturePatched))
      {
        Context.fatalError('NXLibraryPatches: openfl.display3D.textures.TextureBase was ${textureFound ? "typed without the banded upload patch" : "not found"}. Check configureCustomMacros in project.hxp.',
          Context.currentPos());
      }
      if (checkMask)
      {
        for (path => patchedMask in maskShaders)
        {
          if (!patchedMask)
            Context.fatalError('NXLibraryPatches: $path was typed without the mask shader headers (or not found). Check configureCustomMacros in project.hxp.', Context.currentPos());
        }
      }
      if (checkLodBias && (!textureFound || !lodBiasPatched))
      {
        Context.fatalError('NXLibraryPatches: openfl.display3D.textures.TextureBase was ${textureFound ? "typed without the GLES sampler state patch" : "not found"}. Check configureCustomMacros in project.hxp.',
          Context.currentPos());
      }
    });
    return null;
  }

  static function rewriteDecodeCalls(e:Expr, fieldName:String, found:Map<String, Int>):Expr
  {
    return switch (e.expr)
    {
      case ECall({expr: EField({expr: EConst(CIdent('NativeCFFI'))}, fn, _)}, [arg, buffer])
        if ((fn == 'lime_image_load_file' || fn == 'lime_image_load_bytes') && isStockEmptyBuffer(buffer)):
        found.set(fieldName, found.get(fieldName) + 1);
        var target:String = (fn == 'lime_image_load_file') ? 'loadFile' : 'loadBytes';
        var replacement:Expr = macro nx.NXImageDecode.$target($arg);
        replacement.pos = e.pos;
        replacement;
      default:
        ExprTools.map(e, (sub) -> rewriteDecodeCalls(sub, fieldName, found));
    };
  }

  /**
   * Matches `new ImageBuffer(new UInt8Array(Bytes.alloc(0)))`.
   */
  static function isStockEmptyBuffer(e:Expr):Bool
  {
    return switch (e.expr)
    {
      case ENew({name: 'ImageBuffer'}, [{expr: ENew({name: 'UInt8Array'}, [{expr: ECall({expr: EField({expr: EConst(CIdent('Bytes'))}, 'alloc', _)}, [{expr: EConst(CInt('0'))}])}])}]):
        true;
      default:
        false;
    };
  }
}
#end
