// Copyright (C) 2026 The Qt Company Ltd.
// SPDX-License-Identifier: LicenseRef-Qt-Commercial OR GPL-3.0-only

#include <QTest>
#include <memory>
#include <QQuickView>

#include <QtQuick3D/private/qquick3dnode_p.h>
#include <QtQuick3D/private/qquick3dcontentlayer_p.h>
#include <QtQuick3DAssetUtils/private/qquick3druntimeloader_p.h>

#include "../shared/util.h"

class tst_ContentLayerGroup : public QQuick3DDataTest
{
    Q_OBJECT

private slots:
    void propagatesToStaticSubtree();
    void scopesNestedGroup();
    void reStampsOnMaskChange();
    void catchesDynamicallyAddedChild();
    void stampsDeeplyNestedAdd();
    void skipsReparentedOutRoot();
    void stampsReparentedInSubtree();
    void skipsDestroyedRoot();
    void skipsRootMovedToNestedGroup();
    void propagatesToRuntimeLoaderSubtree();
    void keepsExplicitLayersOnUnrelatedChanges();
    void survivesSubtreeOutlivingGroup();

private:
    using Layer = QQuick3DContentLayer;

    QQuickView *load();
    static QQuick3DNode *node(QObject *root, const char *name);
    static bool subtreeHasLayer(QObject *root, int mask);
};

QQuickView *tst_ContentLayerGroup::load()
{
    QQuickView *view = createView(QStringLiteral("contentlayergroup.qml"), QSize(200, 200));
    if (!view)
        return nullptr;
    if (view->status() != QQuickView::Ready) {
        delete view;
        return nullptr;
    }
    if (!QTest::qWaitForWindowExposed(view)) {
        delete view;
        return nullptr;
    }

    // Stamping of static children is scheduled via a queued connection during
    // construction; let it run before the checks.
    QCoreApplication::processEvents();
    if (!waitForFrames(view, 2)) {
        delete view;
        return nullptr;
    }
    return view;
}

QQuick3DNode *tst_ContentLayerGroup::node(QObject *root, const char *name)
{
    return root->findChild<QQuick3DNode *>(QString::fromLatin1(name));
}

bool tst_ContentLayerGroup::subtreeHasLayer(QObject *root, int mask)
{
    const auto nodes = root->findChildren<QQuick3DNode *>();
    for (QQuick3DNode *n : nodes) {
        if (n->layers() != mask)
            return false;
    }
    return !nodes.isEmpty();
}

// Models throughout the group's subtree (including a deeply nested one) inherit
// the group's layer mask.
void tst_ContentLayerGroup::propagatesToStaticSubtree()
{
    QScopedPointer<QQuickView> view(load());
    QVERIFY(view);
    QObject *root = view->rootObject();
    QVERIFY(root);

    QCOMPARE(node(root, "group")->layers(), int(Layer::Layer2));
    QCOMPARE(node(root, "outerModel")->layers(), int(Layer::Layer2));
    QCOMPARE(node(root, "nestedModel")->layers(), int(Layer::Layer2));
}

// A nested ContentLayerGroup owns its own subtree: the outer group does not
// stamp the inner group or its children.
void tst_ContentLayerGroup::scopesNestedGroup()
{
    QScopedPointer<QQuickView> view(load());
    QVERIFY(view);
    QObject *root = view->rootObject();
    QVERIFY(root);

    QCOMPARE(node(root, "innerGroup")->layers(), int(Layer::Layer3));
    QCOMPARE(node(root, "innerModel")->layers(), int(Layer::Layer3));
}

// Changing the group's mask re-stamps the whole subtree, while a nested group's
// subtree stays on its own mask.
void tst_ContentLayerGroup::reStampsOnMaskChange()
{
    QScopedPointer<QQuickView> view(load());
    QVERIFY(view);
    QObject *root = view->rootObject();
    QVERIFY(root);

    QVERIFY(node(root, "group")->setProperty("layers", int(Layer::Layer4)));
    QCoreApplication::processEvents();
    QVERIFY(waitForFrames(view.data(), 2));

    QCOMPARE(node(root, "outerModel")->layers(), int(Layer::Layer4));
    QCOMPARE(node(root, "nestedModel")->layers(), int(Layer::Layer4));
    // The nested group is untouched.
    QCOMPARE(node(root, "innerGroup")->layers(), int(Layer::Layer3));
    QCOMPARE(node(root, "innerModel")->layers(), int(Layer::Layer3));
}

// A node parented under the group after load is stamped too.
void tst_ContentLayerGroup::catchesDynamicallyAddedChild()
{
    QScopedPointer<QQuickView> view(load());
    QVERIFY(view);
    QObject *root = view->rootObject();
    QVERIFY(root);

    QVERIFY(QMetaObject::invokeMethod(root, "addDynamicChild"));
    QTRY_VERIFY(node(root, "dynModel") != nullptr);
    QTRY_COMPARE(node(root, "dynModel")->layers(), int(Layer::Layer2));
}

// A node added deep in the subtree (under nestedModel, not directly under the
// group) is stamped via the targeted re-stamp path.
void tst_ContentLayerGroup::stampsDeeplyNestedAdd()
{
    QScopedPointer<QQuickView> view(load());
    QVERIFY(view);
    QObject *root = view->rootObject();
    QVERIFY(root);

    QVERIFY(QMetaObject::invokeMethod(root, "addDeepChild"));
    QTRY_VERIFY(node(root, "deepModel") != nullptr);
    QTRY_COMPARE(node(root, "deepModel")->layers(), int(Layer::Layer2));
}

// A node recorded as a pending re-stamp root but reparented out of the group
// before the deferred flush runs must not be stamped: isStillInThisGroup()
// skips it, so the marker layer it carries survives.
void tst_ContentLayerGroup::skipsReparentedOutRoot()
{
    QScopedPointer<QQuickView> view(load());
    QVERIFY(view);
    QObject *root = view->rootObject();
    QVERIFY(root);

    QQuick3DNode *nested = node(root, "nestedModel");
    QVERIFY(nested);

    // Records nestedModel as a pending root, then reparents it under a node
    // outside every group; all synchronous, so the flush is still pending.
    QVERIFY(QMetaObject::invokeMethod(root, "reparentOutBeforeFlush"));
    QCOMPARE(nested->parentItem(), node(root, "outsideNode"));

    // Run the deferred flush; nestedModel is no longer in the group, so it keeps
    // the marker layer instead of being re-stamped back to the group's mask.
    QCoreApplication::processEvents();
    QVERIFY(waitForFrames(view.data(), 2));
    QCOMPARE(nested->layers(), int(Layer::Layer6));
}

// An existing subtree moved into the group from outside is stamped in full,
// including descendants of the moved node, and not only the node itself.
void tst_ContentLayerGroup::stampsReparentedInSubtree()
{
    QScopedPointer<QQuickView> view(load());
    QVERIFY(view);
    QObject *root = view->rootObject();
    QVERIFY(root);

    QQuick3DNode *outside = node(root, "outsideModel");
    QQuick3DNode *outsideChild = node(root, "outsideChild");
    QVERIFY(outside);
    QVERIFY(outsideChild);
    QCOMPARE(outside->layers(), int(Layer::Layer7));
    QCOMPARE(outsideChild->layers(), int(Layer::Layer7));

    QVERIFY(QMetaObject::invokeMethod(root, "reparentIn"));
    QCOMPARE(outside->parentItem(), node(root, "outerModel"));

    QTRY_COMPARE(outside->layers(), int(Layer::Layer2));
    QTRY_COMPARE(outsideChild->layers(), int(Layer::Layer2));
}

// Pending roots can disappear before the queued traversal runs.
void tst_ContentLayerGroup::skipsDestroyedRoot()
{
    QScopedPointer<QQuickView> view(load());
    QVERIFY(view);
    QObject *root = view->rootObject();
    QVERIFY(root);

    auto *nested = node(root, "nestedModel");
    QVERIFY(nested);
    QVERIFY(QMetaObject::invokeMethod(root, "addDeepChild"));
    delete nested;

    QCoreApplication::processEvents();
    QCOMPARE(node(root, "outerModel")->layers(), int(Layer::Layer2));
    QVERIFY(QMetaObject::invokeMethod(root, "addDynamicChild"));
    QTRY_COMPARE(node(root, "dynModel")->layers(), int(Layer::Layer2));
}

// The old group must not overwrite a subtree after it moves into a nested group.
void tst_ContentLayerGroup::skipsRootMovedToNestedGroup()
{
    QScopedPointer<QQuickView> view(load());
    QVERIFY(view);
    QObject *root = view->rootObject();
    QVERIFY(root);

    auto *nested = node(root, "nestedModel");
    auto *innerGroup = node(root, "innerGroup");
    QVERIFY(nested);
    QVERIFY(innerGroup);

    // Queue the inner group's traversal first, so a stale outer traversal
    // would overwrite its result and fail the final comparison.
    QQuick3DNode innerChild(innerGroup);
    QVERIFY(QMetaObject::invokeMethod(root, "addDeepChild"));
    nested->setParentItem(innerGroup);

    QCoreApplication::processEvents();
    QCOMPARE(nested->layers(), int(Layer::Layer3));
    QCOMPARE(node(root, "deepModel")->layers(), int(Layer::Layer3));
}

// Load after setup to exercise the already observed loader's childrenChanged
// signal, then replace its subtree before the deferred traversal runs.
void tst_ContentLayerGroup::propagatesToRuntimeLoaderSubtree()
{
    QScopedPointer<QQuickView> view(load());
    QVERIFY(view);
    QObject *root = view->rootObject();
    QVERIFY(root);

    auto *loader = root->findChild<QQuick3DRuntimeLoader *>(QStringLiteral("loader"));
    QVERIFY(loader);
    QCOMPARE(loader->status(), QQuick3DRuntimeLoader::Status::Empty);
    const QUrl source = testFileUrl(QStringLiteral("cube_scene.glb"));
    loader->setSource(source);
    QCOMPARE(loader->status(), QQuick3DRuntimeLoader::Status::Success);
    QTRY_VERIFY(subtreeHasLayer(loader, int(Layer::Layer5)));
    QCOMPARE(loader->layers(), int(Layer::Layer5));

    loader->setSource(QUrl());
    QCOMPARE(loader->status(), QQuick3DRuntimeLoader::Status::Empty);
    loader->setSource(source);
    QCOMPARE(loader->status(), QQuick3DRuntimeLoader::Status::Success);
    QTRY_VERIFY(subtreeHasLayer(loader, int(Layer::Layer5)));
}

// Layers set explicitly on stamped nodes must survive additions and removals
// elsewhere in the group: only the subtree of an added node is stamped, and the
// parent it was added to is left alone.
void tst_ContentLayerGroup::keepsExplicitLayersOnUnrelatedChanges()
{
    QScopedPointer<QQuickView> view(load());
    QVERIFY(view);
    QObject *root = view->rootObject();
    QVERIFY(root);

    QQuick3DNode *outer = node(root, "outerModel");
    QQuick3DNode *nested = node(root, "nestedModel");
    QQuick3DNode *sibling = node(root, "siblingModel");
    QVERIFY(outer);
    QVERIFY(nested);
    QVERIFY(sibling);
    QCOMPARE(sibling->layers(), int(Layer::Layer2));

    outer->setLayers(Layer::Layer6);
    nested->setLayers(Layer::Layer6);
    sibling->setLayers(Layer::Layer7);

    const auto checkUntouched = [&]() {
        QCOMPARE(outer->layers(), int(Layer::Layer6));
        QCOMPARE(nested->layers(), int(Layer::Layer6));
        QCOMPARE(sibling->layers(), int(Layer::Layer7));
    };

    // Added under nestedModel: only the new node is stamped.
    QVERIFY(QMetaObject::invokeMethod(root, "addDeepChild"));
    QTRY_COMPARE(node(root, "deepModel")->layers(), int(Layer::Layer2));
    checkUntouched();

    // Added directly under the group: still only the new node is stamped.
    QVERIFY(QMetaObject::invokeMethod(root, "addDynamicChild"));
    QTRY_COMPARE(node(root, "dynModel")->layers(), int(Layer::Layer2));
    checkUntouched();

    // Removals do not re-stamp anything.
    delete node(root, "deepModel");
    delete node(root, "dynModel");
    QCoreApplication::processEvents();
    checkUntouched();

    // Changing the group's own mask is still authoritative for the whole subtree.
    QVERIFY(node(root, "group")->setProperty("layers", int(Layer::Layer4)));
    QCOMPARE(outer->layers(), int(Layer::Layer4));
    QCOMPARE(nested->layers(), int(Layer::Layer4));
    QCOMPARE(sibling->layers(), int(Layer::Layer4));
}

// The group registers itself as a change listener on every node it stamps.
// Nodes that outlive the group must not call back into it afterwards.
void tst_ContentLayerGroup::survivesSubtreeOutlivingGroup()
{
    QScopedPointer<QQuickView> view(load());
    QVERIFY(view);
    QObject *root = view->rootObject();
    QVERIFY(root);

    QQuick3DNode *group = node(root, "group");
    QVERIFY(group);

    // No QObject parent, so deleting the group does not delete these nodes.
    std::unique_ptr<QQuick3DNode> survivor(new QQuick3DNode);
    std::unique_ptr<QQuick3DNode> survivorChild(new QQuick3DNode);
    survivorChild->setParentItem(survivor.get());
    survivor->setParentItem(group);
    QTRY_COMPARE(survivorChild->layers(), int(Layer::Layer2));

    delete group;
    QVERIFY(survivor->parentItem() == nullptr);

    // Would call into the destroyed group if its listener were left behind.
    QQuick3DNode lateChild;
    lateChild.setParentItem(survivorChild.get());
    QCoreApplication::processEvents();
    QCOMPARE(lateChild.layers(), QQuick3DNode().layers());
    lateChild.setParentItem(nullptr);
}

QTEST_MAIN(tst_ContentLayerGroup)
#include "tst_contentlayergroup.moc"
