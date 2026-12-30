using System;
using System.Collections.Generic;
using System.Reflection;
using UnityEngine;
using UnityEngine.UI;
using GameClient;
using ProtoTable;

public static class MhdlHelper
{
    private static bool sEnabled;
    private static PayPrivilegeFrame sCurrent;
    private static readonly Dictionary<int, PayPrivilegeFrame> sAttached = new Dictionary<int, PayPrivilegeFrame>();

    public static void SetEnabled(bool enabled)
    {
        sEnabled = enabled;
        Debug.Log("[mhdl_helper] enabled=" + enabled);
    }

    public static void Tick()
    {
        if (!sEnabled) return;
        PayPrivilegeFrame pf = FindPayFrame();
        if (pf == null) return;
        sCurrent = pf;
        int key = System.Runtime.CompilerServices.RuntimeHelpers.GetHashCode(pf);
        PayPrivilegeFrame old;
        if (!sAttached.TryGetValue(key, out old) || !object.ReferenceEquals(old, pf))
        {
            sAttached[key] = pf;
            Attach(pf);
        }
        EnsureButtonEnabled(pf);
    }

    private static PayPrivilegeFrame FindPayFrame()
    {
        try
        {
            // 不能走 Singleton.instance 的懒创建：会提前 new ClientSystemManager() 并 Init UI 根，破坏游戏启动。
            // 只读已存在的静态 s_instance；游戏尚未初始化时返回 null。
            ClientSystemManager csm = null;
            FieldInfo sf = typeof(Singleton<ClientSystemManager>).GetField("s_instance", BindingFlags.Static | BindingFlags.NonPublic);
            if (sf != null) csm = sf.GetValue(null) as ClientSystemManager;
            if (csm == null) return null;
            MallPayFrame mp = csm.GetFrame(typeof(MallPayFrame)) as MallPayFrame;
            if (mp != null)
            {
                PayPrivilegeFrame pf = GetFieldValue(mp, "mPayPrivilegeFrame") as PayPrivilegeFrame;
                if (pf != null) return pf;
            }
            Type vipType = typeof(MallPayFrame).Assembly.GetType("GameClient.VipFrame");
            if (vipType != null)
            {
                object vf = csm.GetFrame(vipType);
                if (vf != null)
                {
                    PayPrivilegeFrame pf2 = GetFieldValue(vf, "mPayPrivilegeFrame") as PayPrivilegeFrame;
                    if (pf2 != null) return pf2;
                }
            }
        }
        catch (Exception e) { Debug.Log("[mhdl_helper] find frame error: " + e.Message); }
        return null;
    }

    private static object GetFieldValue(object obj, string name)
    {
        if (obj == null) return null;
        FieldInfo f = obj.GetType().GetField(name, BindingFlags.Instance | BindingFlags.NonPublic | BindingFlags.Public);
        return f == null ? null : f.GetValue(obj);
    }

    private static void Attach(PayPrivilegeFrame pf)
    {
        try
        {
            Button btn = GetFieldValue(pf, "mNowRMBBtn") as Button;
            if (btn == null) { Debug.Log("[mhdl_helper] buy button missing"); return; }
            btn.onClick.RemoveAllListeners();
            btn.onClick.AddListener(OnBuyClick);
            Debug.Log("[mhdl_helper] buy button attached");
        }
        catch (Exception e) { Debug.Log("[mhdl_helper] attach error: " + e); }
    }

    private static void EnsureButtonEnabled(PayPrivilegeFrame pf)
    {
        try
        {
            Button btn = GetFieldValue(pf, "mNowRMBBtn") as Button;
            if (btn != null && !btn.interactable) btn.interactable = true;
            UIGray gray = GetFieldValue(pf, "mNowRMBBtnGray") as UIGray;
            if (gray != null && gray.enabled) gray.enabled = false;
        }
        catch (Exception) { }
    }

    private static void OnBuyClick()
    {
        if (!sEnabled) return;
        PayPrivilegeFrame pf = sCurrent;
        if (pf == null) return;
        try
        {
            List<ItemData> gifts = GetFieldValue(pf, "mVipGiftItemList") as List<ItemData>;
            int idx = -1;
            object idxObj = GetFieldValue(pf, "mVipScorllIndex");
            if (idxObj is int) idx = (int)idxObj;
            int price = 0;
            Text priceText = GetFieldValue(pf, "mNowRMB") as Text;
            if (priceText != null) int.TryParse(priceText.text, out price);
            if (gifts == null || gifts.Count == 0)
            {
                Debug.Log("[mhdl_helper] box buy: gift list empty idx=" + idx);
                return;
            }
            LocalSave.EnsureLoaded();
            LocalInventory.EnsureInit();
            if (price > 0)
            {
                bool ok = LocalSave.SpendMoney(ItemTable.eSubType.POINT, (uint)price);
                if (!ok) Debug.Log("[mhdl_helper] box buy: point not enough price=" + price);
            }
            int delivered = 0;
            for (int i = 0; i < gifts.Count; i++)
            {
                ItemData d = gifts[i];
                if (d == null) continue;
                int tid = d.TableID;
                int num = d.Count > 0 ? d.Count : 1;
                if (num > 9999) num = 9999;
                if (tid > 0 && LocalInventory.AddItem((uint)tid, (ushort)num, false) != null) delivered++;
            }
            LocalSave.MarkDirty();
            LocalSave.Flush();
            LocalInventory.PushSynAll();
            LocalServer.PushMoneySync();
            Debug.Log("[mhdl_helper] box bought idx=" + idx + " price=" + price + " items=" + delivered + "/" + gifts.Count);
        }
        catch (Exception e) { Debug.Log("[mhdl_helper] buy error: " + e); }
    }
}
